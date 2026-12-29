#include "QuestRequirements.h"

#include <Actor/Player.h>
#include <Exd/ExdData.h>
#include <Service.h>
#include <algorithm>
#include <tuple>
#include <unordered_map>
#include <vector>

namespace Sapphire::World::QuestRequirements
{
  namespace
  {
    // Each distinct completed commission earns one letter carrier level.
    constexpr uint32_t postmoogleQuests[] = {
      67017, 67018, 67019, 67020, 67021, 67067, 67068, 67069,
      67106, 67107, 67108, 67109, 67110, 67111, 67112, 67113,
      65569, 65572, 65776, 65777, 65778, 65779, 65780, 66032, 65898
    };

    struct StoryLayer
    {
      uint32_t storyId;
      uint32_t layerSet;
      Excel::StorySequenceStruct milestone;
    };

    auto loadStoryLayers()
    {
      std::unordered_map< uint16_t, std::vector< StoryLayer > > layers;
      auto& exd = Common::Service< Data::ExdData >::ref();
      for( const auto& [ id, row ] : exd.getRows< Excel::Story >() )
      {
        if( !row )
          continue;
        const auto& story = row->data();
        for( size_t slot = 0; slot < std::size( story.LayerSetTerritoryType ); ++slot )
        {
          const auto territory = story.LayerSetTerritoryType[ slot ];
          if( !territory )
            continue;
          // A zero in this territory's column leaves its previous layer intact.
          for( const auto& milestone : story.Sequence )
            if( const auto layer = milestone.LayerSet[ slot ] )
              layers[ territory ].push_back( { id, layer, milestone } );
        }
      }

      // Sequence numbers are local to a Story row. Later chapters revisit
      // earlier territories, sometimes restoring a numerically smaller set.
      for( auto& [ territory, changes ] : layers )
        std::sort( changes.begin(), changes.end(), []( const StoryLayer& a, const StoryLayer& b ) {
          return std::tie( a.storyId, a.milestone.Sequence ) > std::tie( b.storyId, b.milestone.Sequence );
        } );
      return layers;
    }
  }

  bool isPostmoogleQuest( uint16_t questId )
  {
    return std::find( std::begin( postmoogleQuests ), std::end( postmoogleQuests ), 65536u + questId ) !=
           std::end( postmoogleQuests );
  }

  uint8_t deliveryLevel( Entity::Player& player )
  {
    return static_cast< uint8_t >( std::count_if( std::begin( postmoogleQuests ), std::end( postmoogleQuests ),
      [ &player ]( uint32_t id ) { return player.isQuestCompleted( id ); } ) );
  }

  uint32_t storyLayerSet( Entity::Player& player, uint16_t territoryType )
  {
    static const auto layers = loadStoryLayers();
    const auto it = layers.find( territoryType );
    if( it == layers.end() )
      return 0;

    for( const auto& change : it->second )
    {
      const auto& step = change.milestone;
      if( !matches( step.CompletedQuest, step.CompletedQuestOperator, [ & ]( uint32_t id ) {
            return player.isQuestCompleted( id );
          } ) )
        continue;
      if( matchesIndexed( step.AcceptedQuest, step.AcceptedQuestOperator, [ & ]( uint32_t id, size_t slot ) {
            // Turning a quest in removes its active slot but preserves the milestone.
            if( player.isQuestCompleted( id ) )
              return true;
            auto quest = player.getQuest( id );
            return quest && quest->getSeq() >= step.AcceptedQuestSequence[ slot ];
          } ) )
        return change.layerSet;
    }
    return 0;
  }

  bool alliedOffer( Entity::Player& player, uint32_t eventId )
  {
    if( eventId < 67001 || eventId > 67009 )
      return true;
    for( uint8_t tribe = 1; tribe <= 5; ++tribe )
      if( player.tribalRank( tribe ) != TribalJournal::maxRank( tribe ) )
        return false;
    if( eventId > 67003 )
      return true;
    // Call of the Wild has one mutually exclusive offer per Grand Company.
    constexpr uint8_t companies[] = { 2, 1, 3 };
    if( player.getGc() != companies[ eventId - 67001 ] )
      return false;
    for( uint32_t lead = 67001; lead <= 67003; ++lead )
      if( player.hasQuest( lead ) || player.isQuestCompleted( lead ) )
        return false;
    return true;
  }

  bool isJobUnlock( const Excel::Quest& quest )
  {
    // The ten ARR introductions share this story gate and a second class.
    return quest.ClassJob2 > 1 && quest.ClassLevel2 &&
           std::find( std::begin( quest.PrevQuest ), std::end( quest.PrevQuest ), SylphManagement ) != std::end( quest.PrevQuest );
  }

  bool meetsClassLevel( const Excel::Quest& quest, const Entity::Player& player, std::string* reason )
  {
    auto& exd = Common::Service< Data::ExdData >::ref();
    const auto job = static_cast< uint8_t >( player.getClass() );
    auto pPrimary = exd.getRow< Excel::ClassJobCategory >( quest.ClassJob );
    const bool equipped = pPrimary && job < std::size( pPrimary->data().ClassJob ) && pPrimary->data().ClassJob[ job ];
    if( !equipped || player.getLevel() < quest.ClassLevel )
    {
      if( reason )
      {
        auto name = pPrimary ? pPrimary->getString( pPrimary->data().Text.Name ) : "";
        if( name.empty() )
          name = "an eligible class or job";
        *reason = equipped ? fmt::format( "Reach level {} as {}.", quest.ClassLevel, name ) :
                             fmt::format( "Switch to {} at level {} or higher.", name, quest.ClassLevel );
        if( !equipped && pPrimary )
        {
          const auto& jobs = pPrimary->data().ClassJob;
          if( std::count( std::begin( jobs ), std::end( jobs ), true ) == 1 )
          {
            const auto id = std::find( std::begin( jobs ), std::end( jobs ), true ) - std::begin( jobs );
            auto required = exd.getRow< Excel::ClassJob >( static_cast< uint32_t >( id ) );
            if( required && required->data().JobCrystalItemId )
              *reason += " Equip the job's soul crystal.";
          }
        }
      }
      return false;
    }

    // The second category is a prerequisite on a learned class. It need not be equipped.
    if( quest.ClassJob2 <= 1 || !quest.ClassLevel2 )
      return true;

    auto pSecondary = exd.getRow< Excel::ClassJobCategory >( quest.ClassJob2 );
    if( !pSecondary )
      return false;

    const auto& jobs = pSecondary->data().ClassJob;
    for( size_t i = 1; i < std::size( jobs ); ++i )
    {
      if( jobs[ i ] && player.getLevelForClass( static_cast< Common::ClassJob >( i ) ) >= quest.ClassLevel2 )
        return true;
    }
    if( reason )
      *reason = fmt::format( "Train {} to level {}.", pSecondary->getString( pSecondary->data().Text.Name ), quest.ClassLevel2 );
    return false;
  }
}// namespace Sapphire::World::QuestRequirements
