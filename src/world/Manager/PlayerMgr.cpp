#include "PlayerMgr.h"
#include <StatusEffect/StatusEffect.h>
#include "FreeCompany/FcBonuses.h"
#include "xiv_offline/Spiritbond.h"
#include "Manager/PartyMgr.h"
#include <Quest/BattleLeve.h>
#include <Quest/HuntingLog.h>

#include "xiv_offline/OfflineMode.h"
#include "xiv_offline/OfflineParty.h"
#include "xiv_offline/Workshop.h"
#include "ContentFinder/ContentFinder.h"
#include "xiv_offline/OfflineRules.h"
#include "xiv_offline/MonsterRewards.h"
#include <Service.h>

#include <Exd/ExdData.h>
#include <Util/Util.h>
#include <Territory/Land.h>
#include <Territory/InstanceObjectCache.h>
#include <Territory/InstanceContent.h>
#include <Territory/QuestBattle.h>

#include <Manager/TerritoryMgr.h>
#include <Manager/HousingMgr.h>
#include <Manager/QuestMgr.h>
#include <Manager/WarpMgr.h>
#include <Manager/MapMgr.h>

#include <Common.h>

#include <Database/ZoneDbConnection.h>
#include <Database/DbWorkerPool.h>

#include <Network/CommonActorControl.h>
#include <Network/Util/PacketUtil.h>
#include <Network/PacketWrappers/ZoneInventoryPackets.h>

#include <Actor/Player.h>
#include <Actor/BNpc.h>

#include <Inventory/Item.h>

#include <Util/UtilMath.h>
#include <Actor/AreaObject.h>
#include <Manager/StatusEffectMgr.h>

using namespace Sapphire;
using namespace Sapphire::World::Manager;
using namespace Sapphire::Network::Packets;
using namespace Sapphire::Network::Packets::WorldPackets::Server;
using namespace Sapphire::Network::ActorControl;


namespace
{
  bool inSanctuary( const Entity::Player& player )
  {
    const auto zone = player.getTerritoryTypeId();
    auto territory = Common::Service< Data::ExdData >::ref().getRow< Excel::TerritoryType >( zone );
    if( !territory )
      return false;
    switch( territory->data().IntendedUse )
    {
      case TerritoryMgr::Town:
      case TerritoryMgr::Inn:
      case TerritoryMgr::HousingArea:
      case TerritoryMgr::HousingPrivateArea:
      case TerritoryMgr::GoldSaucer:
      case TerritoryMgr::ChocoboSquare:
      case TerritoryMgr::OpenWorld:
        return Common::Service< InstanceObjectCache >::ref().inRestRange( zone, player.getPos() );
      default:
        return false;
    }
  }

  bool combatJob( Common::ClassJob job )
  {
    using Job = Common::ClassJob;
    return ( job >= Job::Gladiator && job <= Job::Thaumaturge ) || ( job >= Job::Paladin && job <= Job::Astrologian );
  }

  uint32_t armouryPercent( const Entity::Player& player )
  {
    const auto level = player.getLevel();
    if( !combatJob( player.getClass() ) )
      return 0;
    for( uint8_t id = 1; id <= static_cast< uint8_t >( Common::ClassJob::Astrologian ); ++id )
    {
      const auto job = static_cast< Common::ClassJob >( id );
      if( combatJob( job ) && player.getLevelForClass( job ) > level )
        return level < 50 ? 100 : 50;
    }
    return 0;
  }
}

Sapphire::Entity::PlayerPtr PlayerMgr::findPlayer( uint32_t entityId ) const
{
  //std::lock_guard<std::mutex> lock( m_sessionMutex );
  auto it = m_playerMapById.find( entityId );

  if( it != m_playerMapById.end() )
    return it->second;

  return nullptr;
}

Sapphire::Entity::PlayerPtr PlayerMgr::findPlayer( uint64_t characterId ) const
{
  //std::lock_guard<std::mutex> lock( m_sessionMutex );
  auto it = m_playerMapByCharacterId.find( characterId );

  if( it != m_playerMapByCharacterId.end() )
    return it->second;

  return nullptr;
}

Sapphire::Entity::PlayerPtr PlayerMgr::findPlayer( const std::string& playerName ) const
{
  //std::lock_guard<std::mutex> lock( m_sessionMutex );
  auto it = m_playerMapByName.find( playerName );

  if( it != m_playerMapByName.end() )
    return it->second;

  return nullptr;
}

Sapphire::Entity::PlayerPtr PlayerMgr::getPlayer( uint32_t entityId )
{
  if( auto pMember = OfflineParty::find( entityId ) )
    return pMember;

  if( auto pPlayer = findPlayer( entityId ) )
    return pPlayer;

  // not found (new character?) - we'll load from DB and hope it's there
  return loadPlayer( entityId );
}

Sapphire::Entity::PlayerPtr PlayerMgr::getPlayer( uint64_t characterId )
{
  if( auto pPlayer = findPlayer( characterId ) )
    return pPlayer;

  // not found (new character?) - we'll load from DB and hope it's there
  return loadPlayer( characterId );
}

Sapphire::Entity::PlayerPtr PlayerMgr::getPlayer( const std::string& playerName )
{
  if( auto pPlayer = findPlayer( playerName ) )
    return pPlayer;

  // not found (new character?) - we'll load from DB and hope it's there
  return loadPlayer( playerName );
}

std::vector< Sapphire::Entity::PlayerPtr > PlayerMgr::searchPlayersByName( const std::string& playerName )
{
  std::vector< Sapphire::Entity::PlayerPtr > results{};

  for( auto& it : m_playerMapByName )
  {
    if( it.first.find( playerName ) != std::string::npos )
      results.push_back( it.second );
  }
  return results;
}

std::string PlayerMgr::getPlayerNameFromDb( uint64_t characterId, bool forceDbLoad )
{
  if( !forceDbLoad )
  {
    if( auto pPlayer = findPlayer( characterId ) )
      return pPlayer->getName();
  }

  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  auto row = db.queryOne( "SELECT name FROM charainfo WHERE characterid = " + std::to_string( characterId ) );

  if( !row )
    return "Obtaining Signature";

  return row->get< std::string >( 1 );
}

Sapphire::Entity::PlayerPtr PlayerMgr::addPlayer( uint64_t characterId )
{
  auto pPlayer = Entity::make_Player();

  if( !pPlayer->loadFromDb( characterId, false ) )
    return nullptr;

  m_playerMapById[ pPlayer->getId() ] = pPlayer;
  m_playerMapByCharacterId[ pPlayer->getCharacterId() ] = pPlayer;
  m_playerMapByName[ pPlayer->getName() ] = pPlayer;

  return pPlayer;
}

Sapphire::Entity::PlayerPtr PlayerMgr::loadPlayer( uint32_t entityId )
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  auto row = db.queryOne( "SELECT CharacterId FROM charainfo WHERE EntityId = " + std::to_string( entityId ) );
  if( !row )
    return nullptr;

  return addPlayer( row->get< uint64_t >( 1 ) );
}

Sapphire::Entity::PlayerPtr PlayerMgr::loadPlayer( uint64_t characterId )
{
  return addPlayer( characterId );
}

Sapphire::Entity::PlayerPtr PlayerMgr::loadPlayer( const std::string& playerName )
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  auto row = db.queryOne( Db::ZoneDbStatements::CHARA_SEL_BY_NAME, playerName );
  if( !row )
    return nullptr;

  return addPlayer( row->get< uint64_t >( 1 ) );
}

bool PlayerMgr::loadPlayers()
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  // no players or failed
  for( auto row : db.query( "SELECT CharacterId FROM charainfo" ) )
  {
    uint64_t characterId = row.get< uint64_t >( 1 );
    if( !addPlayer( characterId ) )
      Logger::error( "Skipping incomplete character {} during startup", characterId );
  }

  return true;
}

Sapphire::Entity::PlayerPtr PlayerMgr::syncPlayer( uint64_t characterId )
{
  // Reload into a candidate: incomplete records must not damage the last good cache entry.
  auto player = Entity::make_Player();
  if( !player->loadFromDb( characterId, true ) )
    return nullptr;

  player->restedExp().restore( player->getRestPoint(), player->getLastDBWrite(),
                               Common::Util::getTimeSeconds(), inSanctuary( *player ) );

  if( auto previous = findPlayer( characterId ) )
  {
    m_playerMapById.erase( previous->getId() );
    m_playerMapByName.erase( previous->getName() );
  }
  m_playerMapById[ player->getId() ] = player;
  m_playerMapByCharacterId[ characterId ] = player;
  m_playerMapByName[ player->getName() ] = player;
  return player;
}

void PlayerMgr::onSkillProc( Entity::Player& player, uint8_t index )
{
  player.setRecastGroup( index, 0.f );
  Network::Util::Packet::sendActorControlSelf( player, player.getId(), ActorControlType::SetRecastTimer, index, 0, 0 );
}

void PlayerMgr::sendLoginMessage( Entity::Player& player )
{
  auto motd = server().getConfig().motd;

  std::istringstream ss( motd );
  std::string msg;
  while( std::getline( ss, msg, ';' ) )
  {
    sendServerNotice( player, msg );
  }
}

void PlayerMgr::onLogin( const Notifications::PlayerLoggedIn& )
{
}

void PlayerMgr::onDeath( const Notifications::PlayerDied& event )
{
  event.player.expChain() = {};
  Workshop::wear( event.player );
}

void PlayerMgr::onLogout( const Notifications::PlayerLoggedOut& event )
{
  event.player.expChain() = {};
  Common::Service< WarpMgr >::ref().cancelWarp( event.player );
  Common::Service< World::ContentFinder >::ref().onLogout( event.player );
  Workshop::logout( event.player );
  Common::Service< QuestMgr >::ref().clearEnemies( event.player.getId() );
  BattleLeve::leave( event.player );
  OfflineParty::logout( event.player );
  auto pZone = Common::Service< TerritoryMgr >::ref().getTerritoryByGuId( event.player.getTerritoryId() );
  if( auto pInstance = pZone ? pZone->getAsInstanceContent() : nullptr )
    pInstance->unbindPlayer( event.player.getId() );
}

void PlayerMgr::sendZoneInSetup( Sapphire::Entity::Player& player )
{
  auto& teriMgr = Common::Service< World::Manager::TerritoryMgr >::ref();
  auto& housingMgr = Common::Service< HousingMgr >::ref();

  auto pZone = teriMgr.getTerritoryByGuId( player.getTerritoryId() );
  if( !pZone )
  {
    Logger::error( "Territory GuID#{} not found!", player.getTerritoryId() );
    return;
  }
  auto& teri = *pZone;
  auto instance = teri.getAsInstanceContent();
  uint8_t levelSync = instance ? instance->getInstanceConfiguration()->data().LevelMax : 0;
  if( auto pBattle = teri.getAsQuestBattle() )
  {
    const auto cap = pBattle->getQuestBattleDetails()->data().SyncLevel;
    if( cap && player.getLevel() > cap )
      levelSync = static_cast< uint8_t >( cap );
  }
  bool updateLevelSync = levelSync || player.getLevelSync();
  if( levelSync != player.getLevelSync() )
  {
    player.setLevelSync( levelSync );
    player.calculateStats();
  }

  Network::Util::Packet::sendLogin( player );

  if( player.isLogin() )
  {
    Network::Util::Packet::sendActorControlSelf( player, player.getId(), SetConfigFlags, player.getConfigFlags(), 1 );
    Network::Util::Packet::sendActorControlSelf( player, player.getId(), SetMaxGearSets, player.getMaxGearSets() );
    for( const auto& packet : makeCurrencySetup( player.getId() ) )
      server().queueForPlayer( player.getCharacterId(), packet );
  }
  player.sendInventory();

  // set flags, will be reset automatically by zoning ( only on client side though )
  //setStateFlag( PlayerStateFlag::BetweenAreas );
  //setStateFlag( PlayerStateFlag::BetweenAreas1 );

  Network::Util::Packet::sendHuntingLog( player );

  if( player.isLogin() )
    Network::Util::Packet::sendPlayerSetup( player );

  Network::Util::Packet::sendRecastGroups( player );
  player.resetEnemyLetters();
  player.expChain() = {};
  Network::Util::Packet::sendBaseParams( player );
  Network::Util::Packet::sendActorControlSelf( player, player.getId(), SetItemLevel, player.getItemLevel() );
  if( player.isLogin() )
  {
    Network::Util::Packet::sendChangeClass( player );
    Network::Util::Packet::sendActorControlSelf( player, player.getId(), SetBuddyStain, 0x24 );
    Network::Util::Packet::sendContentAttainFlags( player );
    player.clearSoldItems();
  }

  Network::Util::Packet::sendActorControlSelf( player, player.getId(), SetMountFlightPermission,
                                               player.aetherCurrents().permitsFlight( player.getTerritoryTypeId() ) );

  // Public zones use a single copy. Clear the previous selection before loading the new zone.
  Network::Util::Packet::sendActorControlSelf( player, player.getId(), SetPublicInstanceIndex, 0 );
  housingMgr.sendLandFlags( player );

  Network::Util::Packet::sendInitZone( player );

  if( player.isLogin() )
  {
    Network::Util::Packet::sendDailyQuests( player );
    Network::Util::Packet::sendQuestRepeatFlags( player );

    auto &questMgr = Common::Service< World::Manager::QuestMgr >::ref();
    questMgr.sendQuestsInfo( player );
    Network::Util::Packet::sendGrandCompany( player );
  }

  teri.onPlayerZoneIn( player );
  BattleLeve::showTrialGuide( player );
  if( updateLevelSync )
  {
    Network::Util::Packet::sendActorControlSelf( player, player.getId(), SetLevelSync, levelSync, player.getId() );
    Network::Util::Packet::sendStatusUpdate( player );
    Network::Util::Packet::sendHudParam( player );
  }

}

void PlayerMgr::onUpdate( Entity::Player& player, uint64_t tickCount )
{
  // todo: shouldnt all this be in Player::update()?
  if( player.getHp() <= 0 && player.getStatus() != Common::ActorStatus::Dead )
  {
    player.die();
  }

  auto& rested = player.restedExp();
  const auto now = Common::Util::getTimeSeconds();
  player.updateFcBonuses( now );
  if( now > rested.checkedAt && rested.update( now, inSanctuary( player ) ) )
    Network::Util::Packet::sendActorControlSelf( player, player.getId(), UpdateRestedExp, rested.seconds );

  BattleLeve::update( player, tickCount );
  Workshop::update( player, tickCount );
  OfflineParty::update( player, tickCount );
  player.battleBuddy().update( player, tickCount );
  player.summon().update( player, tickCount );
  if( player.hasStatusEffect( 737 ) || player.hasStatusEffect( 738 ) )
  {
    auto field = player.getAreaObject();
    const bool inside = player.isAlive() && player.hasStatusEffect( 737 ) && field && field->getActionId() == 3573 &&
                        Common::Util::distance( player.getPos(), field->getPos() ) <= 3.f;
    if( inside && !player.hasStatusEffect( 738 ) )
      Common::Service< StatusEffectMgr >::ref().applyStatusEffectSelf( player.getAsChara(), 738, 30000, 0, {}, 32769, true );
    else if( !inside && player.hasStatusEffect( 738 ) )
      player.removeSingleStatusEffectById( 738 );
  }
  if( !player.isAlive() )
    return;

  checkAutoAttack( player, tickCount );

  /*
  auto& teriMgr = Common::Service< Manager::TerritoryMgr >::ref();
  auto pTeri = teriMgr.getTerritoryByGuId( player.getTerritoryId() );
  if( pTeri )
  {
    auto pNaviProvider = pTeri->getNaviProvider();
    // update with speed 0 to essentially have them as an obstacle
    if( pNaviProvider )
      pNaviProvider->updateAgentPosition( player.getAgentId(), player.getPos(), 1.0f, 0.0f );
  }
  //*/
}

void PlayerMgr::checkAutoAttack( Entity::Player& player, uint64_t tickCount ) const
{
  if( !player.isAutoattackOn() || player.hasStatusEffect( 865 ) || player.hasStatusEffect( 858 ) ||
      player.hasStatusEffect( 848 ) || player.hasAction() || player.getStance() != Common::Active ||
      player.getTargetId() == Common::INVALID_GAME_OBJECT_ID )
    return;

  auto pWeapon = player.getEquippedWeapon();
  const auto last = player.getLastAttack();
  if( !pWeapon || tickCount < last )
    return;
  auto delay = player.hasStatusEffect( 157 ) ? pWeapon->getDelay() * 80 / 100 : pWeapon->getDelay();
  if( player.hasStatusEffect( 799 ) ) delay = delay * 97 / 100;
  if( player.hasStatusEffect( 742 ) ) delay = delay * 90 / 100;
  if( player.hasStatusEffect( 839 ) ) delay = delay * 95 / 100;
  if( auto arrow = player.getStatusEffectById( 831 ) ) delay = delay * ( 100 - arrow->getParam() ) / 100;
  if( player.hasStatusEffect( 738 ) ) delay = delay * 85 / 100;
  if( player.hasStatusEffect( 500 ) || player.hasStatusEffect( 113 ) ) delay = delay * 85 / 100;
  else if( player.hasStatusEffect( 112 ) ) delay = delay * 90 / 100;
  else if( player.hasStatusEffect( 111 ) ) delay = delay * 95 / 100;
  if( tickCount - last < delay )
    return;

  if( auto pTarget = player.lookupTargetById( player.getTargetId() ) )
    player.autoAttack( pTarget->getAsChara() );
}

void PlayerMgr::onMonsterKill( Entity::Player& player, const Entity::BNpc& enemy, uint32_t exp )
{
  if( !exp )
    return;

  if( player.isAlive() && Common::isOfflineSession() )
  {
    auto pZone = Common::Service< TerritoryMgr >::ref().getTerritoryByGuId( player.getTerritoryId() );
    const auto instance = pZone ? pZone->getAsInstanceContent() : nullptr;
    unsigned required = 0;
    if( instance )
    {
      auto& exd = Common::Service< Data::ExdData >::ref();
      if( auto territory = exd.getRow< Excel::TerritoryType >( player.getTerritoryTypeId() ) )
        if( auto condition = exd.getRow< Excel::ContentFinderCondition >( territory->data().ContentFinderConditionId ) )
          required = condition->data().ItemLevel;
    }
    const auto content = World::Spiritbond::combatLevel( enemy.getLevel(), instance ? instance->getInstanceContentId() : 0, required );
    const auto party = player.getPartyId() ? Common::Service< PartyMgr >::ref().getParty( player.getPartyId() ) : nullptr;
    player.gainSpiritbond( World::Spiritbond::Activity::Combat, content, party ? party->PartyCount : 1 );
  }

  // Input is base XP. Apply the rate once, before sharing the chain.
  exp = OfflineRules::scale( exp, OfflineRules::get().monsterExp );
  if( !exp )
    return;

  // Both awards share the pre-level-up chain. A capped owner can still
  // earn companion EXP, but shouldn't see an otherwise empty chain.
  World::ExpChain::Award chain;
  if( player.isAlive() && ( player.getLevel() < Common::MAX_PLAYER_LEVEL ||
      ( player.battleBuddy().active() && player.battleBuddy().progress().nextRankExp() ) ) )
    chain = player.expChain().credit( Common::Util::getTimeMs(), player.getEffectiveLevel(), enemy.getLevel() );

  if( chain.timer )
    Network::Util::Packet::sendActorControlSelf( player, player.getId(), ExpChainMsg, chain.count, chain.timer );
  onGainExp( player, exp, ExpSource::Monster, enemy.getId(), chain.bonus );
  player.battleBuddy().onKill( player, enemy, exp, chain.bonus );
}

uint32_t PlayerMgr::onGainExp( Entity::Player& player, uint32_t exp, ExpSource source, uint32_t sourceId, uint32_t chainBonus )
{
  if( !exp )
    return 0;
  const auto currentExp = player.getCurrentExp();
  uint16_t level = player.getLevel();
  // The job stays in PlayerStatusUpdate. Both EXP controls use its base
  // class (e.g. the 3.3 Black Mage capture sends Thaumaturge, 7).
  auto& exdData = Common::Service< Data::ExdData >::ref();
  auto currentClass = static_cast< uint8_t >( player.getClass() );
  if( auto job = exdData.getRow< Excel::ClassJob >( currentClass ); job && job->data().MainClass )
    currentClass = job->data().MainClass;

  if( level >= Common::MAX_PLAYER_LEVEL )
  {
    player.setCurrentExp( 0 );
    if( currentExp != 0 )
      Network::Util::Packet::sendActorControlSelf( player, player.getId(), UpdateUiExp, currentClass, 0, player.getRestPoint() );

    return 0;
  }
  uint32_t neededExpToLevel = exdData.getRow< Excel::ParamGrow >( level )->data().NextExp;
  uint32_t bonus = source == ExpSource::Monster ? monsterBonusPercent( player ) : 0;
  if( source == ExpSource::Monster || source == ExpSource::Fate )
    bonus += armouryPercent( player );
  // FC actions stack with the other monster/trade modifiers and are
  // reported through the same bonus field below.
  if( source == ExpSource::Monster )
    bonus += World::FcBonuses::value( player, World::FcBonuses::Battle );
  else if( source == ExpSource::Trade )
  {
    if( currentClass >= 8 && currentClass <= 15 ) // Carpenter .. Culinarian
      bonus += World::FcBonuses::value( player, World::FcBonuses::CraftingExp );
    else if( currentClass >= 16 && currentClass <= 18 ) // Miner .. Fisher
      bonus += World::FcBonuses::value( player, World::FcBonuses::GatheringExp );
  }
  // A +10% monster buff and +50% rest became +82% on chain one.
  // Chain the monster modifiers, then consume rest on the base amount.
  if( source == ExpSource::Monster )
    bonus += ( 100 + bonus ) * chainBonus / 100;
  if( source == ExpSource::Monster || source == ExpSource::Trade )
    bonus += player.restedExp().consume( exp, neededExpToLevel );

  exp = std::min( withMonsterBonus( exp, bonus ), UINT32_MAX - currentExp );
  uint32_t gainedExp = exp;
  exp += currentExp;

  while( neededExpToLevel && exp >= neededExpToLevel )
  {
    exp -= neededExpToLevel;
    level += 1;

    if( player.changing() )
    {
      // Persist the awarded level now, but do not publish level effects, stats
      // or achievement events until the turn-in commits.
      const auto previous = player.getLevel();
      player.setLevel( level );
      player.afterCommit( [this, &player, previous, level]
      {
        player.setLevel( previous );
        onLevelChanged( player, level );
      } );
    }
    else
      onLevelChanged( player, level );
    if( level >= Common::MAX_PLAYER_LEVEL )
    {
      exp = 0;
      break;
    }

    neededExpToLevel = exdData.getRow< Excel::ParamGrow >( level )->data().NextExp;
  }

  player.setCurrentExp( exp );

  Network::Util::Packet::sendActorControlSelf( player, player.getId(), GainExpMsg, currentClass, gainedExp, bonus, sourceId );
  Network::Util::Packet::sendActorControlSelf( player, player.getId(), UpdateUiExp, currentClass, player.getCurrentExp(), player.getRestPoint() );
  return gainedExp;
}

void PlayerMgr::onDiscoverArea( Entity::Player& player, int16_t mapId, int16_t subId )
{
  auto& exdData = Common::Service< Data::ExdData >::ref();

  auto info = exdData.getRow< Excel::Map >( mapId );
  if( !info )
  {
    sendDebug( player, "discover(): Could not obtain map data for map_id == {0}", mapId );
    return;
  }

  const auto& mapData = info->data();

  // PlayerSetup stores 160 two-byte entries followed by 20 four-byte entries.
  auto& discovery = player.getDiscoveryBitmask();
  const int width = mapData.IsUint16Discovery ? 2 : 4;
  const int offset = ( mapData.IsUint16Discovery ? 0 : 320 ) + width * mapData.DiscoveryIndex;
  if( mapData.DiscoveryIndex < 0 || offset + width > ( mapData.IsUint16Discovery ? 320 : discovery.size() ) ||
      subId < 0 || subId >= width * 8 )
    return;

  const uint32_t bit = 1u << subId;
  const uint32_t mask = mapData.DiscoveryFlag;
  uint32_t areas = 0;
  for( int i = 0; i < width; ++i )
    areas |= static_cast< uint32_t >( discovery[ offset + i ] ) << ( 8 * i );
  if( !( mask & bit ) || ( areas & bit ) )
    return;

  discovery[ offset + subId / 8 ] |= 1u << ( subId % 8 );
  // In the 3.3 capture all 13 dungeon discoveries update the map without EXP.
  if( Common::Service< TerritoryMgr >::ref().isInstanceContentTerritory( mapData.TerritoryType ) ||
      player.getLevel() >= Common::MAX_PLAYER_LEVEL )
    return;

  const auto growth = exdData.getRow< Excel::ParamGrow >( player.getLevel() );
  if( !growth || growth->data().NextExp <= 0 )
    return;

  // Field discoveries award 0.5%, plus 5% on completion. The capture shows
  // the same 2,810 EXP at both levels 53 and 54. Snapshot before leveling.
  const uint32_t next = growth->data().NextExp;
  const uint32_t areaExp = std::min( next / 200, 2810u );
  const uint32_t completionExp = std::min( next / 20, 28100u );
  const auto rate = OfflineRules::get().explorationExp;
  onGainExp( player, OfflineRules::scale( areaExp, rate ) );
  if( ( ( areas | bit ) & mask ) == mask )
    onGainExp( player, OfflineRules::scale( completionExp, rate ) );
}


////////// Helper ///////////

void PlayerMgr::sendServerNotice( Entity::Player& player, const std::string& message ) //Purple Text
{
  Network::Util::Packet::sendServerNotice( player, message );
}

void PlayerMgr::sendUrgent( Entity::Player& player, const std::string& message ) //Red Text
{
  if( Common::isOfflineSession() )
  {
    Logger::warn( "[World] {}", message );
    return;
  }

  Network::Util::Packet::sendChat( player, Common::ChatType::ServerUrgent, message );
}

void PlayerMgr::sendDebug( Entity::Player& player, const std::string& message ) //Grey Text
{
  if( Common::isOfflineSession() )
  {
    Logger::info( "[World] {}", message );
    return;
  }

  Network::Util::Packet::sendChat( player, Common::ChatType::SystemMessage, message );
}

void PlayerMgr::sendLogMessage( Entity::Player& player, uint32_t messageId, uint32_t param2, uint32_t param3,
                                uint32_t param4, uint32_t param5, uint32_t param6 )
{
  Network::Util::Packet::sendActorControlSelf( player, player.getId(), LogMsg, messageId, param2, param3, param4, param5, param6 );
}

void PlayerMgr::sendBattleTalk( Entity::Player& player, uint32_t battleTalkId, uint32_t handlerId,
                                uint8_t kind, uint32_t nameId, uint32_t talkerId, uint32_t time,
                                const std::vector< uint32_t >& params )
{
  Network::Util::Packet::sendBattleTalk( player, battleTalkId, handlerId, kind, nameId, talkerId, time, params );
}

void PlayerMgr::onNpcKillCredited( const Notifications::NpcKillCredited& event )
{
  BattleLeve::credit( event.player, event.npc );

  auto& player = event.player;
  if( !player.hasReward( Common::UnlockEntry::HuntingLog ) )
    return;

  const auto id = event.npc.getBNpcNameId();
  auto& pExdData = Common::Service< Data::ExdData >::ref();

  auto classJobInfo = pExdData.getRow< Excel::ClassJob >( static_cast< uint8_t >( player.getClass() ) );
  if( !classJobInfo )
    return;

  auto creditLog = [&]( uint8_t category, uint8_t company ) {
    const auto first = HuntingLog::firstRow( category );
    if( !first )
      return false;
    auto& logEntry = player.getHuntingLogEntry( category );
    if( logEntry.rank >= ( company ? 3 : 5 ) )
      return false;

    const auto classOrCompany = company ? company : classJobInfo->data().MainClass;
    auto reward = [&]( uint32_t amount ) {
      if( !company )
        onGainExp( player, OfflineRules::scale( amount, OfflineRules::get().huntingLogExp ) );
      else
      {
        auto rank = pExdData.getRow< Excel::GrandCompanyRank >( player.getGcRankArray()[ company - 1 ] );
        const auto currency = static_cast< Common::CurrencyType >( Common::StormSeal + company - 1 );
        if( rank )
          player.addEarnedCurrency( currency, amount, rank->data().CSMax );
      }
    };

    bool logChanged = false;

    bool allSectionsComplete = true;
    for( int i = 1; i <= 10; ++i )
    {
      bool sectionComplete = true;
      bool sectionChanged = false;
      auto monsterNoteId = first + logEntry.rank * 10 + i - 1;
      auto note = pExdData.getRow< Excel::MonsterNote >( monsterNoteId );

      if( !note )
      {
        allSectionsComplete = false;
        break;
      }

      for( auto x = 0; x < 4; ++x )
      {
        if( !note->data().NeededKills[ x ] )
          continue;
        auto note1 = pExdData.getRow< Excel::MonsterNoteTarget >( note->data().Target[ x ] );
        if( !note1 )
        {
          sectionComplete = false;
          continue;
        }

        if( note1->data().Monster == id && logEntry.entries[ i - 1 ][ x ] < note->data().NeededKills[ x ] )
        {
          logEntry.entries[ i - 1 ][ x ]++;
          Network::Util::Packet::sendActorControlSelf( player, player.getId(), UpdateHuntingLogEntry, monsterNoteId, x, logEntry.entries[ i - 1 ][ x ] );
          logChanged = true;
          sectionChanged = true;
        }
        if( logEntry.entries[ i - 1 ][ x ] != note->data().NeededKills[ x ] )
          sectionComplete = false;
      }
      if( logChanged && sectionComplete && sectionChanged )
      {
        Network::Util::Packet::sendActorControlSelf( player, player.getId(), CompleteHuntingLogEntry,
                                                     monsterNoteId, classOrCompany );
        reward( note->data().RewardExp );
      }
      if( !sectionComplete )
      {
        allSectionsComplete = false;
      }
    }
    if( logChanged && allSectionsComplete )
    {
      Network::Util::Packet::sendActorControlSelf( player, player.getId(), CompleteHuntingLogRank, category, logEntry.rank );
      constexpr uint32_t rankRewards[] = { 2500, 10000, 20000, 30000, 40000 };
      if( !company )
        reward( rankRewards[ logEntry.rank ] );
      if( logEntry.rank < ( company ? 2 : 4 ) )
      {
        logEntry.rank++;
        memset( logEntry.entries, 0, sizeof( logEntry.entries ) );
        Network::Util::Packet::sendActorControlSelf( player, player.getId(),
                                                     company ? UnlockGrandCompanyHuntingLogRank : UnlockHuntingLogRank,
                                                     classOrCompany, logEntry.rank + 1 );
      }
    }

    return logChanged;
  };

  bool changed = creditLog( classJobInfo->data().MonsterNote, 0 );
  const auto company = player.getGc();
  if( company && company <= player.getGcRankArray().size() )
    changed |= creditLog( HuntingLog::companyCategory( company ), company );
  if( changed )
    Network::Util::Packet::sendHuntingLog( player );
}

void PlayerMgr::onExitInstance( Entity::Player& player )
{
  auto& warpMgr = Common::Service< WarpMgr >::ref();

  auto& territoryMgr = Common::Service< TerritoryMgr >::ref();
  auto pZone = territoryMgr.getTerritoryByGuId( player.getTerritoryId() );
  auto pPrevious = territoryMgr.getTerritoryByGuId( player.getPrevTerritoryId() );
  if( !pPrevious || pPrevious->getTerritoryTypeId() != player.getPrevTerritoryTypeId() )
    pPrevious = territoryMgr.getTerritoryByTypeId( player.getPrevTerritoryTypeId() );
  if( !pPrevious || pPrevious == pZone )
    return;
  if( auto pInstance = pZone ? pZone->getAsInstanceContent() : nullptr )
  {
    if( !pInstance->requestExit( player.getId() ) )
      return;
  }

  player.resetHp();
  player.resetMp();
  player.setStatus( Common::ActorStatus::Idle );

  warpMgr.requestMoveTerritory( player, Common::WarpType::WARP_TYPE_CONTENT_END_RETURN,
                                pPrevious->getGuId(), player.getPrevPos(), player.getPrevRot() );
}

void PlayerMgr::onClassJobChanged( Entity::Player& player, Common::ClassJob classJob )
{
  const auto previousClassJob = player.getClass();
  if( previousClassJob != classJob )
  {
    if( player.getCharacterId() && !OfflineParty::isCompanion( player.getId() ) &&
        player.getLevelForClass( previousClassJob ) )
      player.updateDbClass();
    player.expChain() = {};
  }
  player.setClassJob( classJob );
  if( player.getHp() > player.getMaxHp() )
    player.setHp( player.getMaxHp() );

  if( player.getMp() > player.getMaxMp() )
    player.setMp( player.getMaxMp() );

  player.setTp( 0 );

  Network::Util::Packet::sendChangeClass( player );
  Network::Util::Packet::sendStatusUpdate( player );
  Network::Util::Packet::sendActorControl( player.getInRangePlayerIds( true ), player.getId(), ClassJobChange, 4 );
  Network::Util::Packet::sendHudParam( player );

  server().playerEvents().classJobUpdated.publish( { player, previousClassJob, classJob } );
}

void PlayerMgr::onLevelChanged( Entity::Player& player, uint8_t level )
{
  const auto classJob = player.getClass();
  const auto previousLevel = player.getLevel();
  player.setLevel( level );
  player.calculateStats();

  player.setHp( player.getMaxHp() );
  player.setMp( player.getMaxMp() );
  Network::Util::Packet::sendBaseParams( player );
  Network::Util::Packet::sendHudParam( player );
  Network::Util::Packet::sendStatusUpdate( player );
  Network::Util::Packet::sendActorControl( player.getInRangePlayerIds( true ), player.getId(), LevelUpEffect, static_cast< uint8_t >( player.getClass() ), player.getLevel(), player.getLevel() - 1 );

  server().playerEvents().jobLevelChanged.publish( { player, classJob, previousLevel, level } );
  Common::Service< World::Manager::MapMgr >::ref().updateQuests( player );
}

void PlayerMgr::onSongLearned( Entity::Player& player, uint8_t songId, uint32_t itemId )
{
  player.learnSong( songId, itemId );
  Network::Util::Packet::sendActorControlSelf( player, player.getId(), ToggleOrchestrionUnlock, songId, 1, itemId );
}



