#include "tcp_receiver.hh"
#include "debug.hh"

#include <algorithm>
#include <limits>
#include <optional>
#include <string>

using namespace std;

namespace {
constexpr uint16_t MAX_WINDOW = numeric_limits<uint16_t>::max();
}

void TCPReceiver::receive( TCPSenderMessage message )
{
  if ( message.RST ) {
    reader().set_error();
    return;
  }

  if ( message.SYN && not isn_.has_value() ) {
    isn_ = message.seqno;
  }

  if ( not isn_.has_value() ) {
    return;
  }

  const uint64_t checkpoint = absolute_ackno().value_or( 0 );
  const uint64_t absolute_seq = message.seqno.unwrap( isn_.value(), checkpoint );
  const uint64_t data_seq = absolute_seq + static_cast<uint64_t>( message.SYN );

  const auto first_index_from_seq = []( uint64_t seq ) -> optional<uint64_t> {
    if ( seq == 0 ) {
      return nullopt;
    }
    return seq - 1;
  };

  const size_t payload_size = message.payload.size();
  if ( payload_size > 0 ) {
    const auto first_index = first_index_from_seq( data_seq );
    if ( first_index.has_value() ) {
      reassembler_.insert( first_index.value(), std::move( message.payload ), message.FIN );
    }
    return;
  }

  if ( message.FIN ) {
    const auto fin_index = first_index_from_seq( data_seq );
    if ( fin_index.has_value() ) {
      reassembler_.insert( fin_index.value(), std::string {}, true );
    }
  }
}

TCPReceiverMessage TCPReceiver::send() const
{
  TCPReceiverMessage msg;

  const uint64_t available_capacity = writer().available_capacity();
  msg.window_size = static_cast<uint16_t>( min<uint64_t>( available_capacity, MAX_WINDOW ) );
  msg.RST = reader().has_error();

  if ( auto ack_absolute = absolute_ackno() ) {
    msg.ackno = Wrap32::wrap( *ack_absolute, isn_.value() );
  }

  return msg;
}

std::optional<uint64_t> TCPReceiver::absolute_ackno() const
{
  if ( not isn_.has_value() ) {
    return nullopt;
  }

  uint64_t ack = reassembler_.writer().bytes_pushed() + 1;
  if ( reassembler_.writer().is_closed() ) {
    ack += 1;
  }

  return ack;
}
