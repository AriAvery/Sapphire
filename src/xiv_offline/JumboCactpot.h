#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace Sapphire
{
  class Territory;
}

namespace Sapphire::Entity
{
  class Player;
}
namespace Sapphire::World::JumboCactpot
{
  constexpr uint32_t BrokerId = 0x260000;
  constexpr uint32_t CashierId = 0x260001;
  struct Ticket
  {
    uint32_t draw = 0, number = 0, winning = 0;
    uint32_t previousDraw = 0, previousNumber = 0, previousWinning = 0;
    uint32_t claimedDraw = 0;
    uint32_t sold = 0; // Number sold for the requested drawing.

    // Saturday at 19:00 UTC. Keep stored draw numbers relative to the first such Saturday.
    static constexpr uint32_t kWeeklyOffset = 1377975600;
    static constexpr int64_t kWeek = 604800, kHour = 3600;
    static constexpr int64_t kDrawEpoch = kWeeklyOffset % kWeek;
    static constexpr uint32_t kPrice = 100;

    static constexpr int64_t drawTime( uint32_t d ) { return kDrawEpoch + (int64_t)d * kWeek; }
    static constexpr int64_t drawEnd( uint32_t d ) { return drawTime( d ) + kWeek; }
    static constexpr uint32_t drawAt( int64_t t )
    {
      return t < kDrawEpoch ? 0 : (uint32_t)( ( t - kDrawEpoch ) / kWeek );
    }
    static constexpr uint32_t nextDraw( int64_t t ) { return drawAt( t ) + 1; }
    static constexpr bool firstHour( int64_t now, uint32_t d )
    {
      return now >= drawTime( d ) && now < drawTime( d ) + kHour;
    }

    // Publish results once the fourth digit is visible.
    static constexpr uint32_t publishedDraw( int64_t now )
    {
      return now < kDrawEpoch ? 0 : drawAt( now - 20 );
    }

    static constexpr int phase( int64_t drawTime, int64_t now )
    {
      const auto diff = now - drawTime;
      if( diff < -60 || diff >= 30 )
        return 0;
      if( diff < 0 )
      {
        if( diff < -10 )
          return 1;
        return 2;
      }
      if( diff < 5 )
        return 3;
      if( diff < 10 )
        return 4;
      if( diff < 15 )
        return 5;
      if( diff < 20 )
        return 6;
      if( diff < 25 )
        return 7;
      return 8;
    }

    static std::string formatNumber( uint32_t number, int currentPhase )
    {
      std::string digits = std::to_string( number );
      while( digits.size() < 4 )
        digits.insert( digits.begin(), '0' );

      // Phases 4..7 reveal digits right to left; phase 8 reveals all.
      int revealed = 0;
      if( currentPhase >= 8 )
        revealed = 4;
      else if( currentPhase >= 4 )
        revealed = currentPhase - 3;

      std::string result = digits;
      for( int i = 0; i < 4; ++i )
      {
        if( i < 4 - revealed )
          result[ i ] = '*';
      }
      return result;
    }

    // Right-to-left, stops at first mismatch; leading zeros count as digits.
    static uint32_t matches( uint32_t a, uint32_t b )
    {
      uint32_t m = 0;
      for( int i = 0; i < 4; ++i, a /= 10, b /= 10 )
      {
        if( a % 10 != b % 10 )
        {
          break;
        }
        ++m;
      }
      return m;
    }

    static constexpr uint32_t Prizes[ 5 ] = { 1008000, 100800, 10080, 2016, 216 };

    // Zero-based prize rank: 4 matched digits -> 0 (first class), 0 matched -> 4 (fifth class).
    static constexpr uint32_t rank( uint32_t matched ) { return 4u - matched; }
    bool valid() const
    {
      if( !draw )
        return !number && !winning && !claimedDraw && !previousDraw && !previousNumber && !previousWinning;
      return number <= 9999 && winning <= 9999 && previousNumber <= 9999 && previousWinning <= 9999 &&
             ( previousDraw || ( !previousNumber && !previousWinning ) ) && previousDraw < draw && claimedDraw <= draw;
    }

    bool buy( uint32_t upcoming, uint32_t pick, uint32_t winner )
    {
      if( !valid() || draw >= upcoming || pick > 9999 || winner > 9999 )
      {
        return false;
      }
      // Preserve latest ticket as previous
      previousDraw = draw;
      previousNumber = number;
      previousWinning = winning;
      // Set new ticket; claimedDraw intentionally preserved
      draw = upcoming;
      number = pick;
      winning = winner;
      return true;
    }

    bool available( uint32_t upcoming ) const
    {
      if( !valid() || upcoming == 0 )
      {
        return false;
      }
      const uint32_t prev = upcoming - 1;
      if( prev == 0 )
      {
        return false;
      }
      if( prev <= claimedDraw )
      {
        return false;
      }
      return prev == draw || prev == previousDraw;
    }

    bool claim( uint32_t upcoming, uint32_t& matched )
    {
      if( !available( upcoming ) )
      {
        return false;
      }
      const uint32_t prev = upcoming - 1;
      if( draw == prev )
      {
        matched = matches( number, winning );
      }
      else
      {
        matched = matches( previousNumber, previousWinning );
      }
      claimedDraw = prev;
      return true;
    }
  };
  struct Winner
  {
    uint32_t draw;
    uint32_t winning;
    std::string name;
  };
  std::vector< Winner > history( uint32_t elapsed );
  bool tryHistory( Entity::Player& player, uint32_t eventId, uint32_t order );
  void updateCeremony( ::Sapphire::Territory& zone, int64_t now );
  bool load( Entity::Player& player, Ticket& ticket, uint32_t countDraw );
  bool save( Entity::Player& player, const Ticket& ticket, uint32_t newBalance );
  bool getWinner( uint32_t draw, uint32_t& out );
  void pollWeekly( int64_t now );
  bool tryTalk( Entity::Player& player, uint64_t actorId, uint32_t eventId );
}
