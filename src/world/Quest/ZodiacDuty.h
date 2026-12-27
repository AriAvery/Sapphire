#pragma once

#include "Quest.h"

namespace Sapphire::World::ZodiacDuty
{
  // Dungeon trophies live in different journal slots during the collection
  // and delivery steps. Repeated clears must never fill a different slot.
  inline bool credit( Quest& quest, uint32_t content )
  {
    const auto id = 65536u + quest.getId();
    const auto seq = quest.getSeq();
    auto single = [ & ]( uint32_t target, uint8_t next ) {
      if( content != target )
        return false;
      quest.setUI8BH( 1 );
      quest.setSeq( next );
      return true;
    };
    auto pair = [ & ]( uint32_t first, uint32_t second ) {
      if( content == first && !quest.getUI8BL() )
        quest.setUI8BL( 1 );
      else if( content == second && !quest.getUI8CH() )
        quest.setUI8CH( 1 );
      else
        return false;
      if( quest.getUI8BL() && quest.getUI8CH() )
      {
        quest.setUI8CH( 0 );
        quest.setUI8BH( 1 );
        quest.setSeq( seq + 1 );
      }
      return true;
    };
    auto triple = [ & ]( uint32_t first, uint32_t second, uint32_t third, uint8_t next ) {
      if( content == first && !quest.getUI8CH() )
        quest.setUI8CH( 1 );
      else if( content == second && !quest.getUI8CL() )
        quest.setUI8CL( 1 );
      else if( content == third && !quest.getUI8DH() )
        quest.setUI8DH( 1 );
      else
        return false;
      if( quest.getUI8CH() && quest.getUI8CL() && quest.getUI8DH() )
      {
        quest.setUI8CL( 0 );
        quest.setUI8DH( 0 );
        quest.setUI8BH( 1 );
        quest.setUI8BL( 1 );
        quest.setSeq( next );
      }
      return true;
    };
    switch( id )
    {
      case 65893: return seq == 2 ? pair( 13, 20 ) : seq == 4 && pair( 21, 27 );
      case 65894: return seq == 2 ? pair( 5, 19 ) : seq == 4 && pair( 22, 28 );
      case 65895:
      {
        constexpr uint32_t blood[] = { 10, 18, 23, 26 };
        return seq <= 7 && ( seq & 1 ) && single( blood[ seq / 2 ], seq + 1 );
      }
      case 65896: return seq == 3 ? triple( 14, 17, 24, 4 ) : seq == 5 && single( 25, 6 );
      case 67206: return seq == 4 && triple( 20008, 20010, 20009, 255 );
      // Offline equivalent of the level 50 dungeon roulette, excluding MSQ.
      case 66677: return seq == 1 && ( content == 10 || content == 14 || ( content >= 17 && content <= 30 ) ||
                                      content == 32 ) && single( content, 255 );
      default: return false;
    }
  }
}
