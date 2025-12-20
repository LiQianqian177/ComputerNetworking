#include "reassembler.hh"

using namespace std;

void Reassembler::insert( uint64_t first_index, string data, bool is_last_substring )
{
  // 处理is_last_substring，记录最后一个字节的索引
  if ( is_last_substring ) {
    is_last_received_ = true;
    last_index_ = first_index + data.size();
  }

  // 如果数据为空，只处理is_last_substring的情况
  if ( data.empty() ) {
    if ( is_last_received_ && last_index_.has_value() && first_unassembled_ == last_index_.value() ) {
      output_.writer().close();
    }
    return;
  }

  // 计算数据的结束索引
  uint64_t end_index = first_index + data.size();

  // 如果数据在first_unassembled之前，说明是重复的数据，直接丢弃
  if ( end_index <= first_unassembled_ ) {
    // 检查是否需要关闭流
    if ( is_last_received_ && last_index_.has_value() && first_unassembled_ == last_index_.value() ) {
      output_.writer().close();
    }
    return;
  }

  // 如果数据部分在first_unassembled之前，只保留未写入的部分
  if ( first_index < first_unassembled_ ) {
    uint64_t offset = first_unassembled_ - first_index;
    data = data.substr( offset );
    first_index = first_unassembled_;
    end_index = first_index + data.size();
  }

  // 如果数据正好从first_unassembled开始，直接写入ByteStream
  if ( first_index == first_unassembled_ ) {
    // 计算可以写入的字节数（考虑容量限制）
    uint64_t available_capacity = output_.writer().available_capacity();
    uint64_t bytes_to_write = min( available_capacity, data.size() );

    if ( bytes_to_write > 0 ) {
      output_.writer().push( data.substr( 0, bytes_to_write ) );
      first_unassembled_ += bytes_to_write;
    }

    // 检查是否需要关闭流
    if ( is_last_received_ && last_index_.has_value() && first_unassembled_ == last_index_.value() ) {
      output_.writer().close();
    }

    // 如果还有剩余数据（因为容量限制），需要存储
    if ( bytes_to_write < data.size() ) {
      pending_segments_[first_unassembled_] = data.substr( bytes_to_write );
    }

    // 先清理pending_segments_中与已写入数据重叠的片段
    auto seg_it_clean = pending_segments_.begin();
    while ( seg_it_clean != pending_segments_.end() ) {
      uint64_t seg_start = seg_it_clean->first;
      uint64_t seg_end = seg_start + seg_it_clean->second.size();

      // 如果片段完全在first_unassembled之前，说明已经被写入，应该丢弃
      if ( seg_end <= first_unassembled_ ) {
        seg_it_clean = pending_segments_.erase( seg_it_clean );
      } else {
        ++seg_it_clean;
      }
    }

    // 尝试从pending_segments_中写入连续的数据
    while ( !pending_segments_.empty() ) {
      auto seg_it = pending_segments_.begin();
      uint64_t seg_start = seg_it->first;
      uint64_t seg_end = seg_start + seg_it->second.size();

      // 如果片段包含first_unassembled之后的数据
      if ( seg_start <= first_unassembled_ && seg_end > first_unassembled_ ) {
        // 计算需要写入的部分（从first_unassembled开始）
        uint64_t offset = first_unassembled_ - seg_start;
        string data_to_write = seg_it->second.substr( offset );
        uint64_t avail_cap = output_.writer().available_capacity();
        uint64_t bytes_write = min( avail_cap, data_to_write.size() );

        if ( bytes_write > 0 ) {
          output_.writer().push( data_to_write.substr( 0, bytes_write ) );
          first_unassembled_ += bytes_write;
        }

        // 检查是否需要关闭流
        if ( is_last_received_ && last_index_.has_value() && first_unassembled_ == last_index_.value() ) {
          output_.writer().close();
        }

        // 如果还有剩余数据，更新pending_segments_
        if ( bytes_write < data_to_write.size() ) {
          pending_segments_[first_unassembled_] = data_to_write.substr( bytes_write );
          pending_segments_.erase( seg_it );
        } else {
          pending_segments_.erase( seg_it );
        }
      } else {
        break;
      }
    }

    return;
  }

  // 处理乱序插入（holes）：数据在first_unassembled之后
  if ( first_index > first_unassembled_ ) {
    // 计算容量限制：first_unacceptable = first_unassembled + capacity
    uint64_t capacity = output_.writer().available_capacity() + output_.reader().bytes_buffered();
    uint64_t first_unacceptable = first_unassembled_ + capacity;

    // 如果数据完全在容量范围之外，直接丢弃
    if ( first_index >= first_unacceptable ) {
      // 检查是否需要关闭流
      if ( is_last_received_ && last_index_.has_value() && first_unassembled_ == last_index_.value() ) {
        output_.writer().close();
      }
      return;
    }

    // 如果数据部分在容量范围内，只存储在容量范围内的部分
    if ( end_index > first_unacceptable ) {
      data = data.substr( 0, first_unacceptable - first_index );
      end_index = first_unacceptable;
    }

    // 处理重叠：检查新数据是否与已存储的片段重叠
    // 找到所有与新数据重叠的片段
    auto it = pending_segments_.begin();
    while ( it != pending_segments_.end() ) {
      uint64_t seg_start = it->first;
      uint64_t seg_end = seg_start + it->second.size();

      // 如果片段与新数据重叠
      if ( !( end_index <= seg_start || first_index >= seg_end ) ) {
        // 合并重叠的部分
        if ( seg_start < first_index ) {
          // 旧片段在前面，需要保留前面的部分
          string new_data = it->second.substr( 0, first_index - seg_start );
          if ( seg_end > end_index ) {
            // 旧片段在后面也有数据，需要保留后面的部分
            new_data += data;
            new_data += it->second.substr( end_index - seg_start );
            data = new_data;
            first_index = seg_start;
            end_index = seg_end;
          } else {
            // 旧片段完全被新数据覆盖
            new_data += data;
            data = new_data;
            first_index = seg_start;
            end_index = first_index + data.size();
          }
        } else if ( seg_start == first_index ) {
          // 起始位置相同，选择较长的数据
          if ( seg_end > end_index ) {
            // 旧片段更长，保留旧片段
            data = it->second;
            end_index = seg_end;
          }
          // 否则保留新数据
        } else {
          // 新数据在前面，但旧片段在后面有数据
          if ( seg_end > end_index ) {
            // 需要保留旧片段后面的部分
            data += it->second.substr( end_index - seg_start );
            end_index = seg_end;
          }
          // 否则新数据完全覆盖旧片段
        }

        // 删除旧片段
        it = pending_segments_.erase( it );
      } else {
        ++it;
      }
    }

    // 存储合并后的数据
    pending_segments_[first_index] = data;

    // 如果合并后的数据正好从first_unassembled开始，尝试写入
    if ( first_index == first_unassembled_ ) {
      uint64_t avail_cap = output_.writer().available_capacity();
      uint64_t bytes_write = min( avail_cap, data.size() );

      if ( bytes_write > 0 ) {
        output_.writer().push( data.substr( 0, bytes_write ) );
        first_unassembled_ += bytes_write;
      }

      // 检查是否需要关闭流
      if ( is_last_received_ && last_index_.has_value() && first_unassembled_ == last_index_.value() ) {
        output_.writer().close();
      }

      // 如果还有剩余数据，更新pending_segments_
      if ( bytes_write < data.size() ) {
        pending_segments_[first_unassembled_] = data.substr( bytes_write );
        pending_segments_.erase( first_index );
      } else {
        pending_segments_.erase( first_index );
      }

      // 尝试从pending_segments_中写入连续的数据
      while ( !pending_segments_.empty() ) {
        auto seg_it = pending_segments_.begin();
        if ( seg_it->first == first_unassembled_ ) {
          uint64_t avail_cap2 = output_.writer().available_capacity();
          uint64_t bytes_write2 = min( avail_cap2, seg_it->second.size() );

          if ( bytes_write2 > 0 ) {
            output_.writer().push( seg_it->second.substr( 0, bytes_write2 ) );
            first_unassembled_ += bytes_write2;
          }

          // 检查是否需要关闭流
          if ( is_last_received_ && last_index_.has_value() && first_unassembled_ == last_index_.value() ) {
            output_.writer().close();
          }

          // 如果还有剩余数据，更新pending_segments_
          if ( bytes_write2 < seg_it->second.size() ) {
            pending_segments_[first_unassembled_] = seg_it->second.substr( bytes_write2 );
            pending_segments_.erase( seg_it );
          } else {
            pending_segments_.erase( seg_it );
          }
        } else {
          break;
        }
      }
    }

    return;
  }

  // 处理重叠：数据部分在first_unassembled之前，部分在之后
  // 这种情况需要截取在first_unassembled之后的部分
  if ( first_index < first_unassembled_ && end_index > first_unassembled_ ) {
    // 只保留first_unassembled之后的部分
    uint64_t offset = first_unassembled_ - first_index;
    data = data.substr( offset );
    first_index = first_unassembled_;
    end_index = first_index + data.size();

    // 继续处理（递归调用或直接处理）
    // 这里直接处理，因为现在first_index == first_unassembled_
    uint64_t available_capacity = output_.writer().available_capacity();
    uint64_t bytes_to_write = min( available_capacity, data.size() );

    if ( bytes_to_write > 0 ) {
      output_.writer().push( data.substr( 0, bytes_to_write ) );
      first_unassembled_ += bytes_to_write;
    }

    // 检查是否需要关闭流
    if ( is_last_received_ && last_index_.has_value() && first_unassembled_ == last_index_.value() ) {
      output_.writer().close();
    }

    // 如果还有剩余数据，存储
    if ( bytes_to_write < data.size() ) {
      pending_segments_[first_unassembled_] = data.substr( bytes_to_write );
    }

    // 尝试从pending_segments_中写入连续的数据
    while ( !pending_segments_.empty() ) {
      auto seg_it2 = pending_segments_.begin();
      if ( seg_it2->first == first_unassembled_ ) {
        uint64_t avail_cap2 = output_.writer().available_capacity();
        uint64_t bytes_write2 = min( avail_cap2, seg_it2->second.size() );

        if ( bytes_write2 > 0 ) {
          output_.writer().push( seg_it2->second.substr( 0, bytes_write2 ) );
          first_unassembled_ += bytes_write2;
        }

        // 检查是否需要关闭流
        if ( is_last_received_ && last_index_.has_value() && first_unassembled_ == last_index_.value() ) {
          output_.writer().close();
        }

        // 如果还有剩余数据，更新pending_segments_
        if ( bytes_write2 < seg_it2->second.size() ) {
          pending_segments_[first_unassembled_] = seg_it2->second.substr( bytes_write2 );
          pending_segments_.erase( seg_it2 );
        } else {
          pending_segments_.erase( seg_it2 );
        }
      } else {
        break;
      }
    }

    return;
  }
}

uint64_t Reassembler::bytes_pending() const
{
  // 返回pending_segments_中所有片段的总字节数
  uint64_t total_bytes = 0;
  for ( const auto& [index, data] : pending_segments_ ) {
    total_bytes += data.size();
  }
  return total_bytes;
}
