#include "wrapping_integers.hh"
#include "debug.hh"

#include <algorithm>
#include <limits>

using namespace std;

namespace {
constexpr uint64_t WRAP_MOD { 1ULL << 32 };

uint64_t abs_diff( uint64_t a, uint64_t b )
{
  return a > b ? a - b : b - a;
}
} // namespace

Wrap32 Wrap32::wrap( uint64_t n, Wrap32 zero_point )
{
  return zero_point + static_cast<uint32_t>( n );
}

uint64_t Wrap32::unwrap( Wrap32 zero_point, uint64_t checkpoint ) const
{
  const uint64_t offset = static_cast<uint32_t>( raw_value_ - zero_point.raw_value_ );

  uint64_t candidate = offset;
  if ( checkpoint >= offset ) {
    const uint64_t quotient = ( checkpoint - offset ) / WRAP_MOD;
    candidate = quotient * WRAP_MOD + offset;
  }

  uint64_t best = candidate;
  uint64_t best_diff = abs_diff( best, checkpoint );

  if ( candidate >= WRAP_MOD ) {
    const uint64_t prev = candidate - WRAP_MOD;
    const uint64_t diff = abs_diff( prev, checkpoint );
    if ( diff < best_diff || ( diff == best_diff && prev < best ) ) {
      best = prev;
      best_diff = diff;
    }
  }

  if ( candidate <= numeric_limits<uint64_t>::max() - WRAP_MOD ) {
    const uint64_t next = candidate + WRAP_MOD;
    const uint64_t diff = abs_diff( next, checkpoint );
    if ( diff < best_diff || ( diff == best_diff && next < best ) ) {
      best = next;
      best_diff = diff;
    }
  }

  return best;
}
