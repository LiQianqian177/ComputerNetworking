#include "byte_stream.hh"
#include <cstdint>
#include <string_view>

using namespace std;

ByteStream::ByteStream( uint64_t capacity )
  : capacity_( capacity ), error_( false ), buffer(), is_closed_(), bytes_popped_( 0 ), bytes_pushed_( 0 )
{}

bool Writer::is_closed() const
{
  // Your code here.
  return is_closed_;
}

void Writer::push( string data )
{
  // Your code here.
  uint64_t available = available_capacity();
  if ( available == 0 || data.empty() || is_closed_ ) {
    return;
  }

  uint64_t bytes_write_length = min( available, data.length() );
  buffer.append( data.substr( 0, bytes_write_length ) );
  bytes_pushed_ += bytes_write_length;
}

void Writer::close()
{
  // Your code here.
  is_closed_ = 1;
}

uint64_t Writer::available_capacity() const
{
  // Your code here.
  return capacity_ - buffer.size();
}

uint64_t Writer::bytes_pushed() const
{
  // Your code here.
  return bytes_pushed_;
}

bool Reader::is_finished() const
{
  // Your code here.
  // 流结束：已经关闭并且缓冲区为空
  return is_closed_ && buffer.empty();
}

uint64_t Reader::bytes_popped() const
{
  // Your code here.
  return bytes_popped_;
}

string_view Reader::peek() const
{
  // Your code here.
  return string_view( buffer );
}

void Reader::pop( uint64_t len )
{
  // Your code here.
  uint64_t bytes_pop_length = min( len, buffer.size() );
  buffer.erase( 0, bytes_pop_length );
  bytes_popped_ += bytes_pop_length;
}

uint64_t Reader::bytes_buffered() const
{
  // Your code here.
  return buffer.size();
}
