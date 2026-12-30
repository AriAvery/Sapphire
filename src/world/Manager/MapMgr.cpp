#include <Quest/Relic.h>
#include <Common.h>
#include <Service.h>
#include "Quest/QuestRequirements.h"

#include <Exd/ExdData.h>

#include <Event/EventHandler.h>
#include <Event/Director.h>

#include <Network/CommonActorControl.h>
#include <Network/GameConnection.h>
#include <Network/PacketDef/Zone/ServerZoneDef.h>
#include <Network/PacketWrappers/ActorControlSelfPacket.h>

#include <Logging/Logger.h>
#include <unordered_set>
#include <Util/Util.h>

#include <Actor/Player.h>
#include <Inventory/Item.h>

#include "Territory/InstanceObjectCache.h"
#include "Script/ScriptMgr.h"
#include "Script/NativeScriptMgr.h"

#include "MapMgr.h"

#include "Session.h"
#include "WorldServer.h"
#include "DatCategories/InstanceObjectParser.h"

using namespace Sapphire::Event;
using namespace Sapphire::Network::Packets;
using namespace Sapphire::Network::Packets::WorldPackets::Server;
using namespace Sapphire::World::Manager;

bool MapMgr::loadQuests()
{
  const auto startMs = Common::Util::getTimeMs();
  m_questCacheMap.clear();
  m_eNpcCacheMap.clear();
  m_eObjCacheMap.clear();

  if( m_eagerENpcEObjCache )
  {
    auto& exdData = Common::Service< Data::ExdData >::ref();
    m_eNpcCacheMap = exdData.getRows< Excel::ENpcBase >();
    m_eObjCacheMap = exdData.getRows< Excel::EObj >();

    Logger::info( "MapMgr: Hybrid preload enabled - cached {} ENpcBase rows and {} EObj rows, quests lazy ({}ms)",
                  m_eNpcCacheMap.size(),
                  m_eObjCacheMap.size(),
                  Common::Util::getTimeMs() - startMs );
    return true;
  }

  Logger::info( "MapMgr: Deferred EXD preload enabled (quests/enpcs/eobjs cached on demand) in {}ms",
                Common::Util::getTimeMs() - startMs );

  return true;
}

std::shared_ptr< Excel::ExcelStruct< Excel::Quest > > MapMgr::getQuestRow( uint32_t questId )
{
  auto it = m_questCacheMap.find( questId );
  if( it != m_questCacheMap.end() )
    return it->second;

  auto& exdData = Common::Service< Data::ExdData >::ref();
  auto row = exdData.getRow< Excel::Quest >( questId );
  if( row )
    m_questCacheMap.emplace( questId, row );

  return row;
}

std::shared_ptr< Excel::ExcelStruct< Excel::ENpcBase > > MapMgr::getENpcBaseRow( uint32_t eNpcBaseId )
{
  auto it = m_eNpcCacheMap.find( eNpcBaseId );
  if( it != m_eNpcCacheMap.end() )
    return it->second;

  auto& exdData = Common::Service< Data::ExdData >::ref();
  auto row = exdData.getRow< Excel::ENpcBase >( eNpcBaseId );
  if( row )
    m_eNpcCacheMap.emplace( eNpcBaseId, row );

  return row;
}

std::shared_ptr< Excel::ExcelStruct< Excel::EObj > > MapMgr::getEObjRow( uint32_t eObjBaseId )
{
  auto it = m_eObjCacheMap.find( eObjBaseId );
  if( it != m_eObjCacheMap.end() )
    return it->second;

  auto& exdData = Common::Service< Data::ExdData >::ref();
  auto row = exdData.getRow< Excel::EObj >( eObjBaseId );
  if( row )
    m_eObjCacheMap.emplace( eObjBaseId, row );

  return row;
}

void MapMgr::onPlayerWarpFinished( const Notifications::PlayerWarpFinished& event )
{
  updateAll( event.player );
}

void MapMgr::updateAll( Entity::Player& player )
{
  sendPackets( player, getMarkers( player, All ), All );
}

void MapMgr::onActiveQuestChanged( const Notifications::ActiveQuestChanged& event )
{
  // A turn-in already sent the completion batch, including any new offers.
  if( event.kind != Notifications::ActiveQuestChanged::Kind::Completed )
    updateQuests( event.player );
}

void MapMgr::onQuestCompletionUpdated( const Notifications::QuestCompletionUpdated& event )
{
  sendPackets( event.player, getMarkers( event.player, QuestCompletion ), QuestCompletion );
}

void MapMgr::onPlayerClassJobUpdated( const Notifications::PlayerClassJobUpdated& event )
{
  updateQuests( event.player );
}

void MapMgr::updateQuests( Entity::Player& player )
{
  sendPackets( player, getMarkers( player, Quest ), Quest );
}

MapMgr::EventSet MapMgr::getMarkers( Entity::Player& player, UpdateMode mode )
{
  auto& exdData = Common::Service< Data::ExdData >::ref();
  auto& objectCache = Common::Service< Sapphire::InstanceObjectCache >::ref();

  EventSet mapData;

  if( auto eventNpcs = objectCache.getAllENpc( player.getTerritoryTypeId() ) )
  {
    for( const auto& eventNpc : *eventNpcs )
    {
      auto eNpcRow = getENpcBaseRow( eventNpc.second->header.BaseId );
      if( !eNpcRow )
        continue;

      for( const auto& handler : eNpcRow->data().EventHandler )
      {
        const auto npcData = handler.EventHandler;

        if( npcData == 0 )
          continue; // Some npcs have data gaps, so we have to iterate through the entire array

        const auto eventHandlerType = static_cast< EventHandler::EventHandlerType >( npcData >> 16 );

        EventData eventData{ 0, eventNpc.first, npcData };
        switch( eventHandlerType )
        {
          case EventHandler::EventHandlerType::Quest:
            if( mode & Quest )
              insertQuest( player, npcData, eventNpc.first, eventNpc.second->header.BaseId, mapData );
            break;
          case EventHandler::EventHandlerType::GuildLeveAssignment:
          {
            if( ( mode & GuildLeveAssignment ) && player.hasReward( static_cast< Common::UnlockEntry >( 5 ) ) )
            {
              auto guildLeve = exdData.getRow< Excel::GuildleveAssignment >( npcData )->data();

              eventData.iconId = exdData.getRow< Excel::EventIconType >( 5 )->data().MapAvailable + 1;

              if( player.isQuestCompleted( guildLeve.UnlockQuest ) ||
                  ( ( guildLeve.NeedGrandCompanyRank > 0 || npcData == 393217 || npcData == 393223 || npcData == 393225 ) && // Leve npc locations: Bentbranch / Horizon / Swiftperch
                  ( player.isQuestCompleted( 220 ) || player.isQuestCompleted( 687 ) || player.isQuestCompleted( 693 ) ) ) )
              {
                if( guildLeve.NeedGrandCompanyRank > 0 && player.getGc() != 0 )
                {
                  for( int8_t i = 0; i < 3; ++i )
                  {
                    if( player.getGcRankArray()[ i ] >= guildLeve.NeedGrandCompanyRank )
                    {
                      mapData.insert( eventData );
                      break;
                    }
                  }
                }
                else
                {
                  mapData.insert( eventData );
                }
              }
            }
            break;
          }
          case EventHandler::EventHandlerType::CustomTalk:
          {
            // Include only the beginner arena icon yet. There a few other ones, that aren't referenced in the game files (Some examples are: The Triple Triad Tournament npc which has multiple icons and the ocean fishing icon)
            if( ( mode & CustomTalk ) && npcData == 721223 )
            {
              auto customTalk = exdData.getRow< Excel::CustomTalk >( npcData )->data();

              eventData.iconId = customTalk.MapIcon;

              mapData.insert( eventData );
            }
            break;
          }
          case EventHandler::EventHandlerType::GuildOrderGuide:
          {
            if( ( mode & GuildOrderGuide ) && player.hasReward( static_cast< Common::UnlockEntry >( 7 ) ) )
            {
              eventData.iconId = exdData.getRow< Excel::EventIconType >( 6 )->data().MapAvailable + 1;

              mapData.insert( eventData );
            }
            break;
          }
          case EventHandler::EventHandlerType::TripleTriad:
          {
            if( ( mode & TripleTriad ) && npcData == 2293771 ) // Triple Triad Master npc for now only
            {
              eventData.iconId = exdData.getRow< Excel::EventIconType >( 7 )->data().MapAvailable + 1;

              mapData.insert( eventData );
            }
            break;
          }
          default:
            break;
        }
      }
    }
  }

  if( !( mode & Quest ) )
    return mapData;

  if( auto eventObjs = objectCache.getAllEObj( player.getTerritoryTypeId() ) )
  {
    for( const auto& eventObj : *eventObjs )
    {
      auto eObjRow = getEObjRow( eventObj.second->header.BaseId );
      if( !eObjRow )
        continue;

      const auto handlerId = eObjRow->data().EventHandler;
      if( handlerId >> 16 == EventHandler::EventHandlerType::Quest )
        insertQuest( player, handlerId, eventObj.first, eventObj.second->header.BaseId, mapData );
    }
  }

  // The client can resolve objectives from the journal even when the ordinary
  // map loses a tracked destination. Keep the quest handler as well as the
  // layout: several current steps can legitimately point at the same NPC.
  for( uint8_t i = 0; i < 5; ++i )
  {
    const auto slot = player.getQuestTracking( i );
    if( slot < 0 || static_cast< size_t >( slot ) >= player.getQuestArrayRef().size() )
      continue;
    auto& active = player.getQuestByIndex( slot );
    if( !active.getId() || !active.getSeq() )
      continue;
    const uint32_t handler = 0x10000u | active.getId();
    auto row = getQuestRow( handler );
    if( !row )
      continue;
    const auto& sheet = row->data();

    // GaiUsb503 records the chisel and pincers independently in F bits
    // 1 and 2. Both talk objectives are visible until their own turn-in.
    // Other grouped objectives need their script-specific conditions.
    const bool tools = handler == 66408 && active.getSeq() == 1;
    const auto& todos = sheet.QuestTodo;
    if( !tools && std::count_if( std::begin( todos ), std::end( todos ), [&]( const auto& todo ) {
          return todo.TodoSequence == active.getSeq();
        } ) != 1 )
      continue;
    for( const auto& listener : sheet.EventListener )
    {
      if( listener.Sequence != active.getSeq() || listener.Event != EventHandler::Talk ||
          listener.Todo >= std::size( todos ) || listener.ConditionType || listener.VisibleCallback ||
          listener.ConditionCallback || ( listener.AcceptCallback && !tools ) )
        continue;
      if( tools && ( listener.Todo > 1 || active.getBitFlag8( listener.Todo + 1 ) ) )
        continue;
      const auto& todo = todos[ listener.Todo ];
      const auto layout = todo.Marker[ 0 ];
      if( todo.TodoSequence != active.getSeq() || !layout || todo.Marker[ 1 ] || todo.CountableNum )
        continue;
      auto level = exdData.getRow< Excel::Level >( layout );
      if( !level || level->data().TerritoryType != player.getTerritoryTypeId() ||
          !level->data().BaseId || level->data().BaseId != listener.Listener )
        continue;
      auto npc = objectCache.getENpc( layout );
      auto icons = exdData.getRow< Excel::EventIconType >( sheet.IconType );
      if( !npc || npc->header.BaseId != listener.Listener || !icons || !icons->data().MapAvailable )
        continue;

      // 3.3 map icon families use +1 for offers, +3 for steps and +5 for turn-ins.
      const auto offset = active.getSeq() == 0xFF ? 5u : 3u;
      mapData.insert( { icons->data().MapAvailable + offset, layout, handler } );
      if( !tools )
        break;
    }
  }

  return mapData;
}

namespace
{
  // The client also sets HideOfferIcon throughout the post-ARR story.
  // Trace prerequisites from the supported job and story endpoints.
  // The usual registration, visibility and acceptance checks still apply.
  bool onProgressionRoute( uint32_t questId )
  {
    static const auto route = [] {
      auto& exd = Sapphire::Common::Service< Sapphire::Data::ExdData >::ref();
      std::unordered_set< uint32_t > ids;
      std::vector< uint32_t > pending{ 67116, 65771, 66590, 66596, 66602, 66608, 66614, 66620, 66626, 66632, 66638,
                                      67641, 66137, 67212, 67219, 67224, 67231, 67248, 67254, 67561,
                                      67567, 67573, 67600, 67699 };
      while( !pending.empty() )
      {
        const auto id = pending.back();
        pending.pop_back();
        if( !id || !ids.insert( id ).second )
          continue;
        if( auto row = exd.getRow< Excel::Quest >( id ) )
          for( auto previous : row->data().PrevQuest )
            pending.push_back( previous );
      }
      return ids;
    }();
    return route.count( questId ) != 0;
  }
}

void MapMgr::insertQuest( Entity::Player& player, uint32_t questId, uint32_t layoutId, uint32_t baseId, EventSet& mapData )
{
  auto row = getQuestRow( questId );
  if( !row )
    return;
  auto& quest = row->data();
  const auto state = questOfferState( player, questId, baseId, quest );
  if( state == Event::EventHandler::QuestAvailability::Invisible )
    return;

  auto icons = Common::Service< Data::ExdData >::ref().getRow< Excel::EventIconType >( quest.IconType );
  if( !icons )
    return;
  const auto icon = state == Event::EventHandler::QuestAvailability::Available ?
                    icons->data().MapAvailable : icons->data().MapInvalid;
  mapData.insert( { icon + 1u + quest.Repeatable, layoutId, questId } );
}

EventHandler::QuestAvailability MapMgr::questOfferState( Entity::Player& player, uint32_t questId,
    uint32_t baseId, Excel::Quest& quest, std::string* reason )
{
  using State = Event::EventHandler::QuestAvailability;
  if( quest.Client != baseId ||
      ( quest.HideOfferIcon && !QuestRequirements::isTribalQuest( questId, quest.BeastTribe ) && !Sapphire::World::Relic::isQuest( questId ) && !onProgressionRoute( questId ) ) ||
      !isQuestVisible( player, questId, quest ) )
    return State::Invisible;

  auto& scripts = Common::Service< Scripting::ScriptMgr >::ref().getNativeScriptHandler();
  auto script = scripts.getScript< ScriptAPI::QuestScript >( questId );
  if( !script )
    return State::Invisible;

  const auto state = script->getQuestAvailability( player, questId );
  if( state == State::Available && !isQuestAvailable( player, quest, reason ) )
    return State::Locked;
  return state;
}

bool MapMgr::canAcceptQuest( Entity::Player& player, uint32_t questId, Excel::Quest& quest )
{
  return isQuestVisible( player, questId, quest ) && isQuestAvailable( player, quest );
}

bool MapMgr::isQuestAvailable( Entity::Player& player, Excel::Quest& quest, std::string* reason )
{
  if( quest.GrandCompany && quest.GrandCompany != player.getGc() )
    return false;
  if( quest.GrandCompanyRank )
  {
    const auto company = player.getGc();
    const auto& ranks = player.getGcRankArray();
    if( !company || company > ranks.size() || ranks[ company - 1 ] < quest.GrandCompanyRank )
    {
      if( reason )
        *reason = fmt::format( "Reach Grand Company rank {}.", quest.GrandCompanyRank );
      return false;
    }
  }

  if( !QuestRequirements::matches( quest.InstanceContent, quest.InstanceContentOperator, [ & ]( uint32_t id ) {
        return player.getDutyProgress().isCleared( id );
      } ) )
  {
    if( reason )
    {
      auto& exd = Common::Service< Data::ExdData >::ref();
      std::string duties;
      for( auto id : quest.InstanceContent )
      {
        if( !id || player.getDutyProgress().isCleared( id ) )
          continue;
        if( !duties.empty() )
          duties += quest.InstanceContentOperator == 1 ? " and " : " or ";
        auto duty = exd.getRow< Excel::InstanceContent >( id );
        duties += duty ? duty->getString( duty->data().Text.Name ) : fmt::format( "duty {}", id );
      }
      *reason = "Clear " + duties + ".";
    }
    return false;
  }

  if( quest.TimeBegin || quest.TimeEnd )
  {
    const auto now = Sapphire::Common::Util::getEorzeanTimeStamp();
    const auto time = 100 * ( now / 3600 % 24 ) + now / 60 % 60;
    if( quest.TimeBegin <= quest.TimeEnd ? time < quest.TimeBegin || time >= quest.TimeEnd :
                                          time < quest.TimeBegin && time >= quest.TimeEnd )
    {
      if( reason )
        *reason = fmt::format( "Return between {:02}:{:02} and {:02}:{:02} Eorzean time.",
                               quest.TimeBegin / 100, quest.TimeBegin % 100, quest.TimeEnd / 100, quest.TimeEnd % 100 );
      return false;
    }
  }

  return QuestRequirements::meetsClassLevel( quest, player, reason );
}

bool MapMgr::isQuestVisible( Entity::Player& player, uint32_t questId, Excel::Quest& quest )
{
  auto& exdData = Common::Service< Data::ExdData >::ref();

  if( !QuestRequirements::alliedOffer( player, questId ) || !Sapphire::World::Relic::eligible( player, questId ) )
    return false;

  if( player.hasQuest( questId ) || ( player.isQuestCompleted( questId ) && !quest.Repeatable &&
      questId != 67114 && !Sapphire::World::Relic::commission( questId ) ) )
    return false;

  if( quest.ClassJobUnlock )
  {
    // ClassJobUnlock is a ClassJob row ID. WorkIndex is a shared EXP
    // slot and differs even for starting classes such as Pugilist.
    const auto required = static_cast< Common::ClassJob >( quest.ClassJobUnlock );
    if( quest.ClassJobUnlockFlag == 3 )
    {
      auto first = player.getFirstClass();
      if( ( static_cast< uint8_t >( first ) ? first : player.getClass() ) != required )
        return false;
    }
    else if( quest.ClassJobUnlockFlag == 4 )
    {
      if( player.getFirstClass() == required || player.isClassJobUnlocked( required ) )
        return false;
    }
    else
    {
      return false;
    }
  }

  // Was this really ever used?
  if( quest.StartTown && quest.StartTown != player.getStartTown() )
    return false;

  if( Common::CURRENT_EXPANSION_ID < quest.Expansion )
    return false;

  if( quest.Mount && !player.hasMount( quest.Mount ) )
    return false;

  if( quest.GrandCompany && quest.GrandCompany != player.getGc() )
    return false;

  if( quest.Header != 0 && !player.hasReward( static_cast< Common::UnlockEntry >( quest.Header ) ) )
    return false;

  // Older saves can have the introductory conversation marked complete too early.
  if( !player.hasReward( Common::UnlockEntry::GearSets ) && QuestRequirements::isGuildEnrollment( quest ) )
    return false;

  if( !QuestRequirements::matches( quest.PrevQuest, quest.PrevQuestOperator, [ & ]( uint32_t id ) {
        return player.isQuestCompleted( id );
      } ) )
    return false;

  if( QuestRequirements::matches( quest.ExcludeQuest, quest.ExcludeQuestOperator, [ & ]( uint32_t id ) {
        return player.isQuestCompleted( id ) || player.hasQuest( id );
      }, false ) )
    return false;

  if( quest.Festival )
  {
    auto& territoryMgr = Common::Service< Manager::TerritoryMgr >::ref();
    auto& festival = territoryMgr.getCurrentFestival();

    if( quest.Festival != festival.first && quest.Festival != festival.second )
      return false;

    // Don't show festivals with begin state other than 0 yet
    if( quest.FestivalPhaseBegin != 0 )
      return false;
  }

  if( ( quest.Type & 1 ) == 0 )
  {
    auto classJobCategory = exdData.getRow< Excel::ClassJobCategory >( quest.ClassJob );

    if( !classJobCategory )
      return false;

    for( auto i = 1; i <= Common::CLASSJOB_TOTAL; ++i )
    {
      if( i == Common::CLASSJOB_TOTAL )
        return false;

      if( classJobCategory->data().ClassJob[ i ] )
      {
        if( player.getLevelForClass( static_cast< Common::ClassJob >( i ) ) >=  quest.ClassLevel )
          break;
      }
    }
  }
  else
  {
    if( player.getLevel() < quest.ClassLevel )
      return false;
  }

  if( quest.BeastTribe )
  {
    const auto tribe = quest.BeastTribe;
    const auto& journal = player.tribalJournal();
    const bool daily = quest.RepeatCycle == 1;
    if( !journal.eligible( tribe, player.tribalRank( tribe ), quest.BeastReputationRank, daily ) ||
        ( daily && !journal.canTake( static_cast< uint16_t >( questId ), Sapphire::World::TribalJournal::today() ) ) )
      return false;
  }

  if( quest.House )
    return false;

  if( quest.DeliveryQuest )
  {
    // Each distinct postmoogle commission earns one carrier level. Derive
    // it from the journal so relogging and revisiting a quest cannot add levels.
    static constexpr uint32_t deliveries[] = {
      67017, 67018, 67019, 67020, 67021, 67067, 67068, 67069,
      67106, 67107, 67108, 67109, 67110, 67111, 67112, 67113,
      65569, 65572, 65776, 65777, 65778, 65779, 65780, 66032, 65898
    };
    const auto level = std::count_if( std::begin( deliveries ), std::end( deliveries ),
      [ & ]( uint32_t id ) { return player.isQuestCompleted( id ); } );
    if( level < quest.DeliveryQuest )
      return false;
  }

  return true;
}

bool MapMgr::isTripleTriadAvailable( Entity::Player& player, uint32_t tripleTriadId )
{
  // TODO: map out Triple Triad sheet
  /*auto& exdData = Common::Service< Data::ExdData >::ref();
  auto tripleTriad = exdData.getRow< Excel::TripleTriad >( tripleTriadId );

  if( tripleTriad->previousQuestJoin == 1 )
  {
    for( int32_t i = 0; i < 3; i++ )
    {
      if( tripleTriad->previousQuest[ i ] == 0 )
        continue;

      if( !player.isQuestCompleted( tripleTriad->previousQuest[ i ] ) )
        return false;
    }
  }
  else if( tripleTriad->previousQuestJoin == 2 )
  {
    for( int32_t i = 0; i < 3; i++ )
    {
      if( tripleTriad->previousQuest[ i ] == 0 )
        continue;

      if( player.isQuestCompleted( tripleTriad->previousQuest[ i ] ) )
        break;

      if( i == 2 )
        return false;
    }
  }*/

  return true;
}

void MapMgr::sendPackets( Entity::Player& player, const EventSet& mapData, UpdateMode updateMode )
{
  auto& server = Common::Service< World::WorldServer >::ref();
  server.queueForPlayer( player.getCharacterId(), makeActorControlSelf( player.getId(), Network::ActorControl::BeginMapUpdate, updateMode ) );

  auto it = mapData.begin();
  auto remaining = mapData.size();
  auto send = [ & ]( auto pPacket ) {
    auto& data = pPacket->data();
    const auto count = std::min( remaining, std::size( data.iconIds ) );
    data.numOfMarkers = static_cast< uint8_t >( count );
    for( size_t i = 0; i < count; ++i, ++it )
    {
      data.iconIds[ i ] = it->iconId;
      data.layoutIds[ i ] = it->layoutId;
      data.handlerIds[ i ] = it->handlerId;
    }

    remaining -= count;
    server.queueForPlayer( player.getCharacterId(), pPacket );
  };

  // Keep the entire batch between one pair of controls, including an empty refresh.
  do
  {
    if( remaining <= 2 )
      send( makeZonePacket< FFXIVIpcMapMarker2 >( player.getId() ) );
    else if( remaining <= 4 )
      send( makeZonePacket< FFXIVIpcMapMarker4 >( player.getId() ) );
    else if( remaining <= 8 )
      send( makeZonePacket< FFXIVIpcMapMarker8 >( player.getId() ) );
    else if( remaining <= 16 )
      send( makeZonePacket< FFXIVIpcMapMarker16 >( player.getId() ) );
    else if( remaining <= 32 )
      send( makeZonePacket< FFXIVIpcMapMarker32 >( player.getId() ) );
    else if( remaining <= 64 )
      send( makeZonePacket< FFXIVIpcMapMarker64 >( player.getId() ) );
    else
      send( makeZonePacket< FFXIVIpcMapMarker128 >( player.getId() ) );
  } while( remaining );

  server.queueForPlayer( player.getCharacterId(), makeActorControlSelf( player.getId(), Network::ActorControl::FinishMapUpdate ) );
}
