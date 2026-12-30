#include "PacketUtil.h"
#include <Quest/HuntingLog.h>

#include <Exd/ExdData.h>

#include <Manager/MgrUtil.h>
#include <Manager/PartyMgr.h>
#include <Manager/TerritoryMgr.h>

#include <Actor/BNpc.h>
#include <Territory/Territory.h>

#include <Network/CommonActorControl.h>
#include <Network/PacketDef/Zone/ServerZoneDef.h>
#include <Network/PacketWrappers/ActorControlPacket.h>
#include <Network/PacketWrappers/ActorControlSelfPacket.h>
#include <Network/PacketWrappers/ActorControlTargetPacket.h>
#include <Network/PacketWrappers/HudParamPacket.h>
#include <Network/PacketWrappers/HateListPacket.h>
#include <xiv_offline/JumboCactpot.h>
#include <xiv_offline/OfflineParty.h>
#include <Network/PacketWrappers/ModelEquipPacket.h>
#include <Network/PacketWrappers/ConditionPacket.h>
#include <Network/PacketWrappers/RecastGroupPacket.h>
#include <Network/PacketWrappers/RestingPacket.h>
#include <Network/PacketWrappers/PlayerSetupPacket.h>
#include <Network/PacketWrappers/InitZonePacket.h>
#include <Network/PacketWrappers/ServerNoticePacket.h>
#include <Network/PacketWrappers/ChatPacket.h>
#include <Network/PacketWrappers/BattleTalkPacket.h>

using namespace Sapphire;
using namespace Sapphire::World::Manager;
using namespace Sapphire::Network;
using namespace Sapphire::Network::Util::Packet;
using namespace Sapphire::Network::Packets;
using namespace Sapphire::Network::Packets::WorldPackets::Server;
using namespace Sapphire::Network::ActorControl;

void Util::Packet::sendConfigFlags( Entity::Player& player )
{
  auto paramPacket = makeZonePacket< FFXIVIpcConfig >( player.getId() );
  paramPacket->data().configFlags = player.getConfigFlags();
  server().queueForPlayers( player.getInRangePlayerIds( true ), paramPacket );
}

void Util::Packet::sendOnlineStatus( Entity::Player& player )
{
  auto statusPacket = makeZonePacket< FFXIVIpcSetOnlineStatus >( player.getId() );
  statusPacket->data().onlineStatusFlags = player.getFullOnlineStatusMask();
  server().queueForPlayer( player.getCharacterId(), statusPacket );
  if( player.getPartyId() )
  {
    Common::Service< PartyMgr >::ref().sendMemberOnlineStatus( player );
  }

  server().queueForPlayers( player.getInRangePlayerIds( true ),
                            makeActorControl( player.getId(), SetStatusIcon, static_cast< uint8_t >( player.getOnlineStatus() ) ) );
}

void Util::Packet::sendBaseParams( Entity::Player& player )
{
  std::array< uint32_t, 50 > statParams{};
  std::fill( std::begin( statParams ), std::end( statParams ), 0 );

  auto& exd = Common::Service< Data::ExdData >::ref();
  auto baseParamList = exd.getRows< Excel::BaseParam >();

  for( const auto& [ id, row ] : baseParamList )
  {
    if( !row || row->data().PacketIndex < 0 )
      continue;

    statParams[ row->data().PacketIndex ] = player.getStatValue( static_cast< Common::BaseParam >( id ) );
  }

  auto statPacket = makeZonePacket< FFXIVIpcBaseParam >( player.getId() );
  memcpy( statPacket->data().Param, statParams.data(), sizeof( uint32_t ) * statParams.size() );
  server().queueForPlayer( player.getCharacterId(), statPacket );
}

void Util::Packet::sendActionCost( Entity::Chara& source, ActionCostResource resource, uint32_t remaining )
{
  sendActorControl( source.getInRangePlayerIds( true ), source.getId(), ActorControl::ActionCost,
                    static_cast< uint32_t >( resource ), remaining );
}

void Util::Packet::sendHudParam( Entity::Chara& source )
{
  if( source.isPlayer() )
    server().queueForPlayers( source.getInRangePlayerIds( true ), makeHudParam( *source.getAsPlayer() ) );
  else if( source.isBattleNpc() )
    server().queueForPlayers( source.getInRangePlayerIds( false ), makeHudParam( *source.getAsBNpc() ) );
  else
    server().queueForPlayers( source.getInRangePlayerIds( false ), makeHudParam( source ) );
}

void Util::Packet::sendStatusUpdate( Entity::Player& player )
{
  auto playerStatusUpdate = makeZonePacket< FFXIVIpcPlayerStatusUpdate >( player.getId() );
  playerStatusUpdate->data().ClassJob = static_cast< uint8_t >( player.getClass() );
  playerStatusUpdate->data().Lv = player.getEffectiveLevel();
  playerStatusUpdate->data().Lv1 = player.getLevel();
  playerStatusUpdate->data().LvSync = player.getLevelSync();
  playerStatusUpdate->data().Exp = player.getCurrentExp();
  playerStatusUpdate->data().RestPoint = player.getRestPoint();

  server().queueForPlayer( player.getCharacterId(), playerStatusUpdate );
}

void Util::Packet::sendHuntingLog( Entity::Player& player )
{
  auto& exdData = Common::Service< Data::ExdData >::ref();
  for( auto entryCount = 0; entryCount < Common::ARRSIZE_MONSTERNOTE; ++entryCount )
  {
    auto& entry = player.getHuntingLogEntry( entryCount );
    uint64_t completionFlag = 0;
    auto huntPacket = makeZonePacket< FFXIVIpcMonsterNoteCategory >( player.getId() );

    huntPacket->data().contextId = -1;
    huntPacket->data().currentRank = entry.rank;
    huntPacket->data().categoryIndex = entryCount;

    for( int i = 1; i <= 10; ++i )
    {
      auto index0 = i - 1;
      bool allComplete = true;
      auto monsterNoteId = Sapphire::World::HuntingLog::firstRow( entryCount ) + entry.rank * 10 + index0;

      auto monsterNote = exdData.getRow< Excel::MonsterNote >( monsterNoteId );
      if( !monsterNote )
        continue;

      const auto huntEntry = entry.entries[ index0 ];
      for( int x = 0; x < 4; ++x )
      {
        if( ( huntEntry[ x ] == monsterNote->data().NeededKills[ x ] ) && monsterNote->data().NeededKills[ x ] != 0 )
          completionFlag |= ( 1ull << ( index0 * 5 + x ) );
        else if( monsterNote->data().NeededKills[ x ] != 0 )
          allComplete = false;
      }

      if( allComplete )
        completionFlag |= ( 1ull << ( index0 * 5 + 4 ) );

    }

    memcpy( huntPacket->data().killCount, entry.entries, sizeof( entry.entries ) );
    huntPacket->data().completeFlags = completionFlag;
    server().queueForPlayer( player.getCharacterId(), huntPacket );
  }
}

void Util::Packet::sendActorControlSelf( Entity::Player& player, uint32_t srcId, uint16_t category, uint32_t param1, uint32_t param2, uint32_t param3,
                                         uint32_t param4, uint32_t param5, uint32_t param6 )
{
  server().queueForPlayer( player.getCharacterId(), makeActorControlSelf( srcId, category, param1, param2, param3, param4, param5, param6 ) );
}

void Util::Packet::sendActorControlSelf( const std::set< uint64_t >& characterIds, uint32_t srcId, uint16_t category, uint32_t param1,
                                         uint32_t param2, uint32_t param3, uint32_t param4, uint32_t param5, uint32_t param6 )
{
  server().queueForPlayers( characterIds, makeActorControlSelf( srcId, category, param1, param2, param3, param4, param5, param6 ) );
}

void Util::Packet::sendActorControl( Entity::Player& player, uint32_t srcId, uint16_t category, uint32_t param1, uint32_t param2, uint32_t param3, uint32_t param4 )
{
  server().queueForPlayer( player.getCharacterId(), makeActorControl( srcId, category, param1, param2, param3, param4 ) );
}

void Util::Packet::sendActorControl( const std::set< uint64_t >& characterIds, uint32_t srcId, uint16_t category, uint32_t param1,
                                     uint32_t param2, uint32_t param3, uint32_t param4 )
{
  server().queueForPlayers( characterIds, makeActorControl( srcId, category, param1, param2, param3, param4 ) );
}

void Util::Packet::sendActorControlTarget( Entity::Player& player, uint32_t srcId, uint16_t category, uint32_t param1, uint32_t param2, uint32_t param3,
                                           uint32_t param4, uint64_t targetId )
{
  server().queueForPlayer( player.getCharacterId(), makeActorControlTarget( srcId, category, param1, param2, param3, param4, targetId ) );
}

void Util::Packet::sendActorControlTarget( const std::set< uint64_t >& characterIds, uint32_t srcId, uint16_t category, uint32_t param1,
                                           uint32_t param2, uint32_t param3, uint32_t param4, uint64_t targetId )
{
  server().queueForPlayers( characterIds, makeActorControlTarget( srcId, category, param1, param2, param3, param4, targetId ) );
}

void Sapphire::Network::Util::Packet::sendBattleTalk( Entity::Player& player, uint32_t battleTalkId, uint32_t handlerId,
                                                      uint8_t kind, uint32_t nameId, uint32_t talkerId, uint32_t time,
                                                      const std::vector< uint32_t >& params )
{
  auto pPacket = makeBattleTalk( player.getId(), battleTalkId, handlerId, kind, nameId, talkerId, time, params );
  server().queueForPlayer( player.getCharacterId(), pPacket );
}

void Util::Packet::sendTitleList( Entity::Player& player )
{
  auto titleListPacket = makeZonePacket< FFXIVIpcTitleList >( player.getId() );
  memcpy( titleListPacket->data().TitleFlagsArray, player.getTitleList().data(), sizeof( titleListPacket->data().TitleFlagsArray ) );
  server().queueForPlayer( player.getCharacterId(), titleListPacket );
}

void Util::Packet::sendGrandCompany( Entity::Player& player )
{
  auto gcAffPacket = makeZonePacket< FFXIVIpcGrandCompany >( player.getId() );
  gcAffPacket->data().ActiveCompanyId = player.getGc();
  gcAffPacket->data().MaelstromRank = player.getGcRankArray()[ 0 ];
  gcAffPacket->data().TwinAdderRank = player.getGcRankArray()[ 1 ];
  gcAffPacket->data().ImmortalFlamesRank = player.getGcRankArray()[ 2 ];
  server().queueForPlayer( player.getCharacterId(), gcAffPacket );
}

void Util::Packet::sendDeletePlayer( Entity::Player& player, uint32_t actorId, uint8_t spawnIndex )
{
  auto freeActorSpawnPacket = makeZonePacket< FFXIVIpcActorFreeSpawn >( player.getId() );
  freeActorSpawnPacket->data().actorId = actorId;
  freeActorSpawnPacket->data().spawnId = spawnIndex;
  server().queueForPlayer( player.getCharacterId(), freeActorSpawnPacket );
}

void Util::Packet::sendDeleteObject( Entity::Player& player, uint8_t spawnIndex )
{
  auto freeObjectSpawnPacket = makeZonePacket< FFXIVIpcDeleteObject >( player.getId() );
  freeObjectSpawnPacket->data().Index = spawnIndex;
  server().queueForPlayer( player.getCharacterId(), freeObjectSpawnPacket );
}

void Util::Packet::sendHateList( Entity::Player& player )
{
  if( World::OfflineParty::isCompanion( player.getId() ) )
    return;
  auto& teriMgr = Common::Service< World::Manager::TerritoryMgr >::ref();

  auto zone = teriMgr.getTerritoryByGuId( player.getTerritoryId() );
  if( !zone )
    return;

  auto hateRankPacket = makeZonePacket< FFXIVIpcHaterList >( player.getId() );
  auto& attackers = hateRankPacket->data();
  attackers.Count = 0;
  const auto& slots = player.getActorIdToHateSlotMap();
  auto target = slots.count( player.getTargetId() ) ? zone->getActiveBNpcByEntityId( player.getTargetId() ) : nullptr;
  auto hateListPacket = makeHateList( player.getId(), target.get() );
  for( const auto& [ id, slot ] : slots )
  {
    if( attackers.Count == std::size( attackers.List ) )
      break;
    auto pBNpc = zone->getActiveBNpcByEntityId( id );
    if( !pBNpc || !pBNpc->isAlive() || !pBNpc->hateListHasActor( player.getAsChara() ) )
      continue;

    // The enemy list retains zero-percent entries while the party is engaged.
    auto& entry = attackers.List[ attackers.Count++ ];
    entry.Id = id;
    entry.Rate = enmityRate( pBNpc->hateListGetValue( player.getAsChara() ), pBNpc->hateListGetHighestValue() );
  }

  Entity::Player::EnmityDisplay next;
  next.target = player.getTargetId();
  const auto& ranks = hateListPacket->data();
  for( size_t i = 0; i < ranks.Count; ++i )
    next.ranking.emplace_back( ranks.List[ i ].Id, ranks.List[ i ].Value );
  for( size_t i = 0; i < attackers.Count; ++i )
    next.attackers.emplace_back( attackers.List[ i ].Id, attackers.List[ i ].Rate );

  auto& previous = player.enmityDisplay();
  if( next.target != previous.target || next.ranking != previous.ranking )
    server().queueForPlayer( player.getCharacterId(), hateListPacket );
  if( next.attackers != previous.attackers )
    server().queueForPlayer( player.getCharacterId(), hateRankPacket );
  previous = std::move( next );
}

void Util::Packet::sendMount( Entity::Player& player )
{
  auto mountId = player.getCurrentMount();
  auto inRangePlayerIds = player.getInRangePlayerIds( true );
  if( mountId != 0 )
  {
    Network::Util::Packet::sendActorControl( inRangePlayerIds, player.getId(), SetStatus, static_cast< uint8_t >( Common::ActorStatus::Mounted ) );
  }
  else
  {
    if( player.isAlive() )
      Network::Util::Packet::sendActorControl( inRangePlayerIds, player.getId(), SetStatus, static_cast< uint8_t >( Common::ActorStatus::Idle ) );
  }

  if( player.isAlive() )
  {
    // The rider receives the mode bit alongside the existing server conditions.
    auto conditions = std::make_shared< ConditionPacket >( player );
    const auto mode = mountId ? Common::ActorStatus::Mounted : Common::ActorStatus::Idle;
    conditions->data().conditionFlags[ 0 ] = 1u << static_cast< uint8_t >( mode );
    server().queueForPlayer( player.getCharacterId(), conditions );
  }

  if( mountId && player.battleBuddy().active() )
  {
    auto zone = Common::Service< TerritoryMgr >::ref().getTerritoryByGuId( player.getTerritoryId() );
    auto buddy = zone ? zone->getActiveBNpcByEntityId( player.battleBuddy().actorId() ) : nullptr;
    if( buddy && buddy->isAlive() && buddy->getBuddyOwner().get() == &player )
    {
      // Only observers of both actors see the battle chocobo fade before the mount appears.
      for( auto viewer : buddy->getInRangePlayerIds() )
      {
        if( viewer != player.getCharacterId() && inRangePlayerIds.count( viewer ) )
        {
          server().queueForPlayer( viewer, makeActorControl( buddy->getId(), ActorFateOut1 ) );
        }
      }
    }
  }

  auto mountPacket = makeZonePacket< FFXIVIpcMount >( player.getId() );
  mountPacket->data().id = mountId;
  server().queueForPlayers( inRangePlayerIds, mountPacket );
}

void Util::Packet::sendEquip( Entity::Player& player )
{
  server().queueForPlayers( player.getInRangePlayerIds( true ), std::make_shared< ModelEquipPacket >( player ) );
  sendActorControlSelf( player, player.getId(), SetItemLevel, player.getItemLevel() );
  sendActorControlSelf( player, player.getId(), SetPatternInvalid, player.getInvalidPatterns() );
}

void Util::Packet::sendCondition( Entity::Player& player )
{
  server().queueForPlayer( player.getCharacterId(), std::make_shared< ConditionPacket >( player ) );
}

void Util::Packet::sendRecastGroups( Entity::Player& player )
{
  server().queueForPlayer( player.getCharacterId(), std::make_shared< RecastGroupPacket >( player ) );
}

void Util::Packet::sendAchievementList( Entity::Player& player )
{
  auto achvData = player.getAchievementData();
  auto achvPacket = makeZonePacket< FFXIVIpcAchievement >( player.getId() );
  std::memcpy( &achvPacket->data().complete[ 0 ], &achvData.unlockList[ 0 ], sizeof( achvPacket->data().complete ) );
  std::memcpy( &achvPacket->data().history[ 0 ], &achvData.history[ 0 ], sizeof( achvPacket->data().history ) );
  server().queueForPlayer( player.getCharacterId(), achvPacket );
}

void Util::Packet::sendRestingUpdate( Entity::Player& player )
{
  server().queueForPlayers( player.getInRangePlayerIds( true ), std::make_shared< RestingPacket >( player ) );
}

void Util::Packet::sendLogin( Entity::Player& player )
{
  auto initPacket = makeZonePacket< FFXIVIpcLogin >( player.getId() );
  initPacket->data().playerActorId = player.getId();
  server().queueForPlayer( player.getCharacterId(), initPacket );
}

void Util::Packet::sendPlayerSetup( Entity::Player& player )
{
  server().queueForPlayer( player.getCharacterId(), makePlayerSetup( player ) );
}

void Util::Packet::sendChangeClass( Entity::Player& player )
{
  auto classInfo = makeZonePacket< FFXIVIpcChangeClass >( player.getId() );
  auto& borrowAction = player.getBorrowAction();
  classInfo->data().ClassJob = static_cast< uint8_t >( player.getClass() );
  classInfo->data().Lv = player.getLevel();
  classInfo->data().Lv1 = player.getEffectiveLevel();
  classInfo->data().Login = player.isLogin() ? 1 : 0;
  static_assert( sizeof( classInfo->data().BorrowAction ) == sizeof( borrowAction ) );
  std::memcpy( classInfo->data().BorrowAction, borrowAction.data(), sizeof( borrowAction ) );
  const auto& bonus = player.getPhysicalBonus();
  std::copy( bonus.begin(), bonus.end(), classInfo->data().PhysicalBonus );
  server().queueForPlayer( player.getCharacterId(), classInfo );
}

void Util::Packet::sendContentAttainFlags( Entity::Player& player )
{
  const auto& progress = player.getDutyProgress();
  auto pClears = makeZonePacket< FFXIVIpcContentClearFlags >( player.getId() );
  auto pUnlocks = makeZonePacket< FFXIVIpcContentAttainFlags >( player.getId() );
  std::copy( progress.clears().begin(), progress.clears().end(), pClears->data().flags );
  std::copy( progress.unlocks().begin(), progress.unlocks().end(), pUnlocks->data().flags );
  server().queueForPlayer( player.getCharacterId(), pClears );
  server().queueForPlayer( player.getCharacterId(), pUnlocks );
}

void Util::Packet::sendInitZone( Entity::Player& player )
{
  player.enmityDisplay() = {};
  auto& teriMgr = Common::Service< World::Manager::TerritoryMgr >::ref();
  auto pZone = teriMgr.getTerritoryByGuId( player.getTerritoryId() );
  if( !pZone )
  {
    Logger::error( "Territory GuID#{} not found!", player.getTerritoryId() );
    return;
  }
  auto& teri = *pZone;
  auto packet = makeInitZone( player, teri );
  if( packet->data().LayerSetId )
    Logger::info( "InitZone territory {} story layer {}", packet->data().TerritoryType, packet->data().LayerSetId );
  const auto id = player.getId();
  const bool enteringDuty = ( packet->data().Flag & InitZonePacket::EnterDuty ) != 0;
  // Leave the default 3.3 client action queuing intact.
  server().queueForPlayer( player.getCharacterId(), {
    packet,
    makeActorControlSelf( id, SetGsWeeklyLotOffsetTime, World::JumboCactpot::Ticket::kWeeklyOffset ),
    makeActorControlSelf( id, ActorControl::MoveType, enteringDuty ? 1u : 0u )
  } );
}

void Util::Packet::sendDailyQuests( Entity::Player& player )
{
  auto packet = makeZonePacket< FFXIVIpcDailyQuests >( player.getId() );
  const auto& journal = player.tribalJournal();
  if( journal.day == Sapphire::World::TribalJournal::today() )
  {
    for( size_t i = 0; i < journal.accepted.size() && journal.accepted[ i ]; ++i )
    {
      auto& slot = packet->data().dailyQuestArray[ i ];
      slot.questId = journal.accepted[ i ];
      slot.flags = player.hasQuest( slot.questId ) ? 0 : 1;
    }
  }
  server().queueForPlayer( player.getCharacterId(), packet );
}

void Util::Packet::sendQuestRepeatFlags( Entity::Player& player )
{
  server().queueForPlayer( player.getCharacterId(), makeZonePacket< FFXIVIpcQuestRepeatFlags >( player.getId() ) );
}

void Util::Packet::sendServerNotice( Entity::Player& player, const std::string& message )
{
  server().queueForPlayer( player.getCharacterId(), std::make_shared< ServerNoticePacket >( player.getId(), message ) );
}

void Util::Packet::sendChat( Entity::Player& player, Common::ChatType chatType, const std::string& message )
{
  server().queueForPlayer( player.getCharacterId(), std::make_shared< ChatPacket >( player, chatType, message ) );
}
