#pragma once

#include <ForwardsZone.h>
#include "TribalJournal.h"
#include <cstddef>
#include <cstdint>
#include <string>

namespace Excel
{
  struct Quest;
}

namespace Sapphire::World::QuestRequirements
{
  constexpr uint32_t SylphManagement = 66049;
  // The introductions and the allied chain have no BeastTribe field.
  constexpr bool isTribalQuest( uint32_t eventId, uint8_t tribe )
  {
    if( tribe )
      return TribalJournal::supported( tribe );
    if( eventId >= 67001 && eventId <= 67009 )
      return true;
    for( auto first : TribalJournal::firstStory )
      if( eventId == first - 1 )
        return true;
    return false;
  }

  bool isPostmoogleQuest( uint16_t questId );
  uint8_t deliveryLevel( Entity::Player& player );
  bool alliedOffer( Entity::Player& player, uint32_t eventId );

  bool isJobUnlock( const Excel::Quest& quest );
  bool meetsClassLevel( const Excel::Quest& quest, const Entity::Player& player, std::string* reason = nullptr );
  uint32_t storyLayerSet( Entity::Player& player, uint16_t territoryType );

  // Empty slots in the Excel arrays are padding. An empty set imposes no requirement.
  template< typename Ids, typename Predicate >
  bool matchesIndexed( const Ids& ids, uint8_t operation, Predicate satisfied, bool empty = true )
  {
    if( operation != 1 && operation != 2 )
      return empty;

    const bool requireAll = operation == 1;
    bool found = false;
    std::size_t slot = 0;
    for( const auto id : ids )
    {
      const auto index = slot++;
      if( !id )
        continue;

      found = true;
      if( satisfied( id, index ) != requireAll )
        return !requireAll;
    }
    return found ? requireAll : empty;
  }

  template< typename Ids, typename Predicate >
  bool matches( const Ids& ids, uint8_t operation, Predicate satisfied, bool empty = true )
  {
    return matchesIndexed( ids, operation, [ & ]( auto id, std::size_t ) { return satisfied( id ); }, empty );
  }
}// namespace Sapphire::World::QuestRequirements
