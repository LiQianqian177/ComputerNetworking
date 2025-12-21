#include "tcp_sender.hh"
#include "debug.hh"
#include "tcp_config.hh"
#include "wrapping_integers.hh"

using namespace std;

// 构造函数中初始化 current_RTO_ms_
TCPSender::TCPSender( ByteStream&& input, Wrap32 isn, uint64_t initial_RTO_ms )
  : input_( std::move( input ) )
  , isn_( isn )
  , initial_RTO_ms_( initial_RTO_ms )
  , next_seqno_( 0 )
  , ackno_( 0 )
  , window_size_( 1 )
  , syn_sent_( false )
  , fin_sent_( false )
  , outstanding_segments_()
  , current_RTO_ms_( initial_RTO_ms )
  , timer_elapsed_( 0 )
  , timer_running_( false )
  , consecutive_retransmissions_( 0 )
  , total_time_ms_( 0 )
{}

// 生成一个空的 TCPSenderMessage
TCPSenderMessage TCPSender::make_empty_message() const
{
  TCPSenderMessage msg;
  // 将 next_seqno_ 转换为 Wrap32
  msg.seqno = Wrap32::wrap( next_seqno_, isn_ );
  // 如果流有错误，设置 RST 标志
  if ( input_.has_error() ) {
    msg.RST = true;
  }
  return msg;
}

// 返回未确认的序列号数量
uint64_t TCPSender::sequence_numbers_in_flight() const
{
  uint64_t total = 0;
  for (const auto& pair : outstanding_segments_) {
    total += pair.second.seg.sequence_length();
  }
  return total;
}

// 返回连续重传次数
uint64_t TCPSender::consecutive_retransmissions() const
{
  return consecutive_retransmissions_;
}

// 接收来自接收方的消息，更新窗口和确认号
void TCPSender::receive( const TCPReceiverMessage& msg )
{
  // 如果收到 RST 标志，设置错误
  if ( msg.RST ) {
    input_.set_error();
    return;
  }

  // 如果 ackno 为空，说明接收方还没有收到 SYN，窗口大小默认为 1
  if ( !msg.ackno.has_value() ) {
    window_size_ = msg.window_size;
    return;
  }

  // 将 ackno 转换为绝对序列号
  uint64_t new_ackno = msg.ackno.value().unwrap( isn_, ackno_ );

  // 如果新的 ackno 大于当前的 ackno 且不超过 next_seqno_，说明收到了新的确认
  // 如果 ackno 超过 next_seqno_，说明是不可能的 ackno，应该忽略
  if ( new_ackno > ackno_ && new_ackno <= next_seqno_ ) {
    // 更新 ackno
    ackno_ = new_ackno;

    // 移除所有已完全确认的段
    auto it = outstanding_segments_.begin();
    while ( it != outstanding_segments_.end() ) {
      uint64_t seg_start = it->first;
      uint64_t seg_end = seg_start + it->second.seg.sequence_length();
      // 如果段的结束序列号 <= ackno，说明已完全确认
      if ( seg_end <= ackno_ ) {
        it = outstanding_segments_.erase( it );
      } else {
        ++it;
      }
    }

    // 重置 RTO 为初始值
    current_RTO_ms_ = initial_RTO_ms_;

    // 重置连续重传次数
    consecutive_retransmissions_ = 0;

    // 如果还有未确认的数据，重启定时器
    if ( !outstanding_segments_.empty() ) {
      timer_running_ = true;
      timer_elapsed_ = 0;
    } else {
      // 如果没有未确认的数据，停止定时器
      timer_running_ = false;
      timer_elapsed_ = 0;
    }
  }

  // 更新窗口大小
  window_size_ = msg.window_size;
}

// 从输出流推送数据，填充窗口
void TCPSender::push( const TransmitFunction& transmit )
{
  // 计算可用窗口大小
  uint64_t available_window = window_size_;
  if ( available_window == 0 ) {
    // 如果窗口大小为 0，假装窗口大小为 1（用于探测）
    available_window = 1;
  }

  // 计算已使用的窗口大小
  uint64_t used_window = next_seqno_ - ackno_;

  // 计算剩余可用窗口
  uint64_t remaining_window = ( available_window > used_window ) ? ( available_window - used_window ) : 0;

  // 继续发送，直到窗口满或没有数据可发送
  while ( remaining_window > 0 ) {
    TCPSenderMessage msg;
    msg.seqno = Wrap32::wrap( next_seqno_, isn_ );

    // 如果还没有发送 SYN，设置 SYN 标志
    if ( !syn_sent_ ) {
      msg.SYN = true;
      syn_sent_ = true;
      remaining_window--; // SYN 占用一个序列号
    }

    // 计算可以发送的 payload 大小
    uint64_t max_payload = min( remaining_window, static_cast<uint64_t>( TCPConfig::MAX_PAYLOAD_SIZE ) );

    // 从 ByteStream 读取数据（只有在流未关闭且有数据时才读取）
    if ( max_payload > 0 && !input_.reader().is_finished() && input_.reader().bytes_buffered() > 0 ) {
      string_view data = input_.reader().peek();
      uint64_t payload_size = min( max_payload, static_cast<uint64_t>( data.size() ) );
      msg.payload = string( data.substr( 0, payload_size ) );
      input_.reader().pop( payload_size );
      remaining_window -= payload_size;
    }

    // 如果流已关闭且还没有发送 FIN，设置 FIN 标志
    if ( input_.reader().is_finished() && !fin_sent_ && remaining_window > 0 ) {
      msg.FIN = true;
      fin_sent_ = true;
      remaining_window--; // FIN 占用一个序列号
    }

    // 如果流有错误，设置 RST 标志
    if ( input_.has_error() ) {
      msg.RST = true;
    }

    // 如果消息有内容（SYN、payload、FIN 或 RST），发送它
    if ( msg.sequence_length() > 0 || msg.RST ) {
      // 只有占用序列号的消息才需要跟踪为 outstanding segment
      if ( msg.sequence_length() > 0 ) {
        // 记录发送时间和段
        OutstandingSegment out_seg;
        out_seg.seg = msg;
        out_seg.time_sent = total_time_ms_;
        outstanding_segments_[next_seqno_] = out_seg;

        // 更新 next_seqno_
        next_seqno_ += msg.sequence_length();

        // 如果定时器没有运行，启动它
        if ( !timer_running_ ) {
          timer_running_ = true;
          timer_elapsed_ = 0;
        }
      }

      // 发送消息
      transmit( msg );

      // 如果消息只有 RST 而没有其他内容，退出循环（避免无限循环）
      if ( msg.RST && msg.sequence_length() == 0 ) {
        break;
      }
    } else {
      // 如果没有内容可发送，退出循环
      break;
    }
  }
}

// 处理时间流逝，检查是否需要重传
void TCPSender::tick( uint64_t ms_since_last_tick, const TransmitFunction& transmit )
{
  // 更新总时间
  total_time_ms_ += ms_since_last_tick;

  // 如果定时器正在运行，更新已过时间
  if ( timer_running_ ) {
    timer_elapsed_ += ms_since_last_tick;

    // 如果定时器已过期
    if ( timer_elapsed_ >= current_RTO_ms_ ) {
      // 找到最早（序列号最小）的未确认段
      if ( !outstanding_segments_.empty() ) {
        auto earliest = outstanding_segments_.begin();
        OutstandingSegment& seg = earliest->second;

        // 重传这个段
        transmit( seg.seg );

        // 如果窗口大小不为 0，进行指数退避
        if ( window_size_ > 0 ) {
          // 增加连续重传次数
          consecutive_retransmissions_++;
          // 指数退避：RTO 翻倍
          current_RTO_ms_ *= 2;
        }

        // 重置定时器
        timer_elapsed_ = 0;
        // 更新段的发送时间
        seg.time_sent = total_time_ms_;
      } else {
        // 如果没有未确认的段，停止定时器
        timer_running_ = false;
        timer_elapsed_ = 0;
      }
    }
  }
}
