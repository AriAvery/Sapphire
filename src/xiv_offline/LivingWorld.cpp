#include "LivingWorld.h"
#include "AdventurerTasks.h"
#include "AdventurerLife.h"
#include "SimCompanies.h"
#include "FcSocialProfile.h"
#include "FcActivityHistory.h"
#include <ctime>
#include <iomanip>
#include <cstring>
#include "CompanionWarp.h"
#include "Action/Resurrection.h"
#include "OfflineMode.h"
#include "OfflineRules.h"
#include <Action/Action.h>
#include <Manager/ActionMgr.h>
#include <Inventory/Item.h>
#include "OfflineParty.h"
#include "OfflinePartyInternal.h"
#include <nlohmann/json.hpp>
#include <Actor/BNpc.h>
#include <Actor/Emotes.h>
#include <Actor/Player.h>
#include <Exd/ExdData.h>
#include <Logging/Logger.h>
#include <Math/CalcStats.h>
#include <Manager/FateMgr.h>
#include <Manager/TerritoryMgr.h>
#include <Network/CommonActorControl.h>
#include <Network/PacketWrappers/ChatPacket.h>
#include <Network/PacketWrappers/PlayerSpawnPacket.h>
#include <Network/PacketWrappers/ModelEquipPacket.h>
#include <Network/Util/PacketUtil.h>
#include <Service.h>
#include <Territory/Territory.h>
#include <Util/UtilMath.h>
#include <WorldServer.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <random>
#include <sstream>

using namespace Sapphire;
using namespace Sapphire::World;
using namespace Sapphire::Network::Packets::WorldPackets::Server;

namespace
{
  using namespace AdventurerTasks;
  using Position = Common::Vector3;

  using namespace AdventurerLife;
  constexpr auto maxVisitors = Common::OfflineRoster::suggestions.size();
  constexpr uint32_t firstVisitorId = 0x1ffe0000;
  constexpr uint64_t huntTimeoutMs = 65000;

  Profiles loadProfiles()
  {
    Profiles profiles;
    std::set< std::string > names;
    try
    {
      std::ifstream input( "data/xiv_offline/adventurers.json" );
      for( const auto& row : nlohmann::json::parse( input ) )
      {
        const auto slot = row.at( "slot" ).get< int >();
        const auto race = row.at( "race" ).get< int >();
        const auto job = row.at( "job" ).get< int >();
        const auto level = row.at( "level" ).get< int >();
        const auto name = row.at( "name" ).get< std::string >();
        const auto greeting = row.value( "greeting", std::string{} );
        if( slot < 1 || slot > rosterSize || !profiles[ slot - 1 ].name.empty() ||
            race < 1 || race > Common::OfflineRoster::races.size() || !OfflinePartyDetail::isCombat( job ) ||
            level < 1 || level > Common::MAX_PLAYER_LEVEL || !Common::OfflineRoster::validName( name ) ||
            greeting.size() > 255 || !names.insert( Common::OfflineRoster::key( name ) ).second )
        {
          Logger::warn( "Skipping invalid adventurer slot {}", slot );
          continue;
        }

        profiles[ slot - 1 ] = { name, static_cast< uint8_t >( race ), static_cast< uint8_t >( job ),
                                 static_cast< uint8_t >( level ), greeting };
      }
    } catch( const nlohmann::json::exception& e )
    {
      Logger::error( "Cannot load adventurers: {}", e.what() );
    }
    for( size_t i = 0; i < rosterSize; ++i )
    {
      if( i >= originalSize && profiles[ i ].name.empty() )
      {
        auto profile = extraProfile( i );
        if( names.insert( Common::OfflineRoster::key( profile.name ) ).second )
          profiles[ i ] = std::move( profile );
      }
      personalize( profiles[ i ], i );
    }
    return profiles;
  }

  struct Directory
  {
    Profiles profiles = loadProfiles();
    Companies companies;

    Directory()
    {
      try
      {
        std::ifstream input( "data/xiv_offline/companies.json" );
        if( !input || !companies.read( nlohmann::json::parse( input ), profiles ) )
          Logger::error( "Cannot load data/xiv_offline/companies.json" );
      } catch( const nlohmann::json::exception& e )
      {
        Logger::error( "Cannot load adventurer companies: {}", e.what() );
      }
    }
  };

  const Directory& directory()
  {
    static const Directory instance;
    return instance;
  }

  const Profiles& identities()
  {
    return directory().profiles;
  }

  std::string fcTimestamp( uint32_t timestamp )
  {
    std::time_t raw = static_cast< std::time_t >( timestamp );
    const auto* timeInfo = std::gmtime( &raw );
    char buffer[ 32 ] = {};
    if( !timeInfo || !std::strftime( buffer, sizeof( buffer ), "%d %b %H:%M", timeInfo ) )
      return std::to_string( timestamp );
    return buffer;
  }

  const char* fcActivity( uint8_t activity )
  {
    switch( activity )
    {
      case 0: return "went hunting";
      case 1: return "joined a duty";
      default: return "teamed up";
    }
  }

  struct Traveller : OfflinePartyDetail::Companion {
    size_t profile = 0;
    const Profile* identity = nullptr;
    Assignment assignment;
    size_t step = 0;
    std::weak_ptr< Entity::BNpc > enemy;
    Position destination{};
    uint64_t nextPlan = 0;
    uint64_t deadline = 0;
    uint64_t huntUntil = 0;
    uint32_t lastEnemyHp = 0;
    uint64_t nextFateCheck = 0;
    uint64_t departAt = 0;
    uint64_t idleUntil = 0;
    uint64_t jumpUntil = 0;
    uint64_t nextJump = 0;
    uint64_t returnAt = 0;
    uint64_t nextCare = 0;
    uint64_t nextPotion = 0;
    uint64_t groupUntil = 0;
    uint32_t leader = 0;
    std::weak_ptr< Action::Action > noticedCast;
    uint64_t reactAt = 0;
    bool dodge = false;
    bool escaping = false;
    uint16_t work = 0;
    uint64_t nextWork = 0;
    bool away = false;
    bool greeted = false;
    bool defeated = false;
  };

  struct Population : Journal {
    uint32_t territory = 0;
    bool town = false;
    bool mounts = false;
    VisitorRules rules;
    std::weak_ptr< Sapphire::Territory > zone;
    std::weak_ptr< Entity::Player > observer;
    std::unique_ptr< CompanionNavigation > pNavigation;
    std::array< Traveller, maxVisitors > travellers{};
    Area area;
    std::vector< Position > entrances;
    std::mt19937 random;
    FcActivityHistory history;
    uint64_t nextGreeting = 0;
    uint64_t nextConversation = 0;
    uint64_t replyAt = 0;
    uint32_t replying = 0;
    uint32_t addressed = 0;
    std::string answer;
    uint64_t now = 0;
    uint64_t nextBackground = 0;
  };

  // Visitors have no session or territory cell. Only their own opponent gets
  // a reciprocal combat target, and their observer receives the visual updates.
  std::map< uint64_t, Population > populations;

  std::string progressPath( const Entity::Player& owner )
  {
    return OfflinePartyDetail::partyFolder + std::to_string( owner.getCharacterId() ) + ".journeys";
  }

  void save( const Entity::Player& owner, Population& state )
  {
    if( !state.dirty )
      return;

    OfflinePartyDetail::persist( progressPath( owner ), state.write() );
    OfflinePartyDetail::persist( progressPath( owner ) + ".fc", state.history.write() );
    state.dirty = false;
  }

  void enter( Entity::Player& owner, Population& state, uint64_t tick )
  {
    state.territory = owner.getTerritoryId();
    auto& mgr = Common::Service< Manager::TerritoryMgr >::ref();
    const auto type = owner.getTerritoryTypeId();
    auto pZone = mgr.getTerritoryByGuId( state.territory );
    auto pInfo = mgr.getTerritoryDetail( type );
    using Use = Manager::TerritoryMgr::TerritoryIntendedUse;
    if( !pZone || !pInfo || pZone->getTerritoryTypeId() != type || mgr.isPrivateTerritory( type ) ||
        pZone->getAsQuestBattle() || pZone->getAsInstanceContent() || !pZone->getNaviProvider() )
      return;

    state.town = pInfo->data().IntendedUse == Use::Town;
    state.mounts = !state.town && pInfo->data().Mount;
    if( !state.town && pInfo->data().IntendedUse != Use::OpenWorld )
      return;

    if( !( state.town ? state.rules.townLimit : state.rules.fieldLimit ) )
      return;

    state.pNavigation = std::make_unique< CompanionNavigation >( pZone->getNaviProvider() );
    state.random.seed( static_cast< uint32_t >( owner.getCharacterId() ^ tick ^ type ) );
    state.nextGreeting = tick + 5000;
    std::ifstream progress( progressPath( owner ) );
    state.read( progress );
    std::ifstream fcIn( progressPath( owner ) + ".fc" );
    state.history.read( fcIn );
    state.zone = pZone;
    state.observer = owner.getAsPlayer();
    state.area = AdventurerTasks::load( type, state.rules );
    for( const auto& stop : state.area.stops )
      state.entrances.push_back( stop.position );
    if( !state.town )
    {
      for( const auto& [ id, pMob ] : pZone->getBNpcs() )
      {
        if( !pMob->getFateId() && !pMob->getTriggerOwnerId() && !pMob->getBoundEncounterId() && !pMob->getRank() )
          state.entrances.push_back( pMob->getSpawnPos() );
      }
    }
  }

  Position around( Population& state, const Position& center, float minRadius, float maxRadius )
  {
    const float angle = std::uniform_real_distribution< float >( 0.f, 6.2831853f )( state.random );
    const float radius = std::uniform_real_distribution< float >( minRadius, maxRadius )( state.random );
    return { center.x + radius * std::sin( angle ), center.y, center.z + radius * std::cos( angle ) };
  }


  size_t chooseProfile( Population& state, const Profiles& profiles, const Entity::Player& owner,
                        const std::vector< Entity::BNpcPtr >& enemies )
  {
    uint32_t localLevel = 0;
    size_t count = 0;
    for( const auto& pMob : enemies )
    {
      if( pMob && !pMob->getFateId() && !pMob->getTriggerOwnerId() && !pMob->getRank() && pMob->getEnemyType() != Common::Friendly )
      {
        localLevel += pMob->getLevel();
        ++count;
      }
    }
    if( count )
      localLevel /= count;

    const auto type = owner.getTerritoryTypeId();
    std::vector< size_t > candidates;
    for( size_t i = 0; i < profiles.size(); ++i )
    {
      if( profiles[ i ].name.empty() || profiles[ i ].name == owner.getName() || state.memory[ i ].returnAfter > state.now )
        continue;
      if( std::any_of( state.travellers.begin(), state.travellers.end(), [ i ]( const auto& t ) { return t.pActor && t.profile == i; } ) )
        continue;
      candidates.push_back( i );
    }

    // Shuffle the full roster first so guild eligibility does not change
    // the random stream used to place the visitor on a nearby route.
    std::shuffle( candidates.begin(), candidates.end(), state.random );
    if( !state.town )
      candidates.erase( std::remove_if( candidates.begin(), candidates.end(), [&]( size_t i ) {
        const auto level = profiles[ i ].level + state.journeys[ i ] / journeysPerLevel;
        return !canRoam( type, profiles[ i ].job, level, localLevel );
      } ), candidates.end() );
    if( candidates.empty() )
      return rosterSize;
    const auto hour = static_cast< unsigned >( state.now / 3600 % 24 );
    auto score = [ & ]( size_t i ) {
      const auto& p = profiles[ i ];
      const auto& m = state.memory[ i ];
      const auto level = p.level + state.journeys[ i ] / journeysPerLevel;
      int value = p.awake( hour ) ? 4 : 0;
      if( state.town && ( p.personality == Artisan || p.personality == Social ) )
        value += 2;
      if( localLevel && level >= localLevel && level <= localLevel + 6 )
        value += 24;
      if( m.zone == type )
        value += m.returnAfter && state.now < m.returnAfter + 150 ? 60 : 3;
      if( m.friendSlot && std::any_of( state.travellers.begin(), state.travellers.end(), [ & ]( const auto& t ) {
            return t.pActor && t.profile + 1 == m.friendSlot;
          } ) )
        value += 6;
      if( p.company && fcIsActive( p.company, hour )
          && level >= FC_PROFILES[ p.company ].recruitMinLevel )
      {
        const auto* company = directory().companies.view( p.company );
        const bool fellowNearby = std::any_of( state.travellers.begin(), state.travellers.end(),
          [ & ]( const auto& t ) {
            return t.pActor && t.profile != i
              && profiles[ t.profile ].company == p.company;
          } );
        if( fellowNearby )
        {
          value += 3;
          if( company && company->rankOf( static_cast< uint16_t >( i + 1 ) ) == CompanyRank::Officer
              && ( state.now / 1800 ) % 2 == 0 )
            value += 2;
        }
      }
      if( state.town && fcIsActive( p.company, hour ) )
        value += fcActivityBias( p.company );
      if( std::find( state.recent.begin(), state.recent.end(), i ) != state.recent.end() )
        value -= 50;
      return value;
    };
    return *std::max_element( candidates.begin(), candidates.end(), [ & ]( auto a, auto b ) {
      return score( a ) < score( b );
    } );
  }

  bool place( Population& state, size_t slot, const Position& observer, bool arriving, Position& result )
  {
    std::vector< Position > starts;
    for( const auto& pos : state.entrances )
    {
      const auto d = Common::Util::distance( observer, pos );
      if( d > ( arriving ? 55.f : 15.f ) && d < ( arriving ? 82.f : 62.f ) )
        starts.push_back( pos );
    }
    std::shuffle( starts.begin(), starts.end(), state.random );
    for( size_t i = 0; i < std::min< size_t >( starts.size(), 20 ); ++i )
    {
      auto point = around( state, starts[ i ], 2.f, 5.f );
      if( std::any_of( state.travellers.begin(), state.travellers.end(), [ & ]( const auto& t ) {
            return t.pActor && Common::Util::distance( t.pActor->getPos(), point ) < 6.f;
          } ) )
        continue;
      if( state.pNavigation->place( slot, point, point, result ) )
        return true;
    }
    return false;
  }

  // Check claims only when starting an ordinary hunt.
  // Once engaged, other players can join without invalidating either side's attacks.
  bool attackable( Entity::Player& owner, const Entity::BNpcPtr& pMob )
  {
    if( !pMob || !pMob->isAlive() || pMob->isQuestEnemy() || pMob->getTerritoryId() != owner.getTerritoryId() ||
        !owner.isInRangeSet( pMob ) || pMob->getBoundInstanceId() || pMob->getPermissionInvisibility() ||
        pMob->getEnemyType() == Common::Friendly || pMob->getState() == Entity::BNpcState::Retreat ||
        pMob->getInvincibilityType() != Common::InvincibilityNone ||
        pMob->hasFlag( Entity::Untargetable | Entity::Invisible | Entity::Invincible | Entity::StayAlive | Entity::PassiveObject ) )
      return false;

    // FATE waves may have a parent monster as their trigger owner.
    return pMob->getFateId() || ( !pMob->getBoundEncounterId() && !pMob->getTriggerOwnerId() && !pMob->getRank() );
  }

  const Fate* activeFate( const Population& state, uint16_t id )
  {
    auto zone = state.zone.lock();
    auto mgr = zone ? zone->getFateMgr() : nullptr;
    return mgr && state.rules.fates ? mgr->activeFate( id ) : nullptr;
  }

  bool canFight( const Population& state, Entity::Player& owner, Entity::Player& visitor, const Entity::BNpcPtr& pMob )
  {
    if( !state.rules.combat || !visitor.isAlive() || !attackable( owner, pMob ) || visitor.getFateId() != pMob->getFateId() )
      return false;
    if( !pMob->getFateId() )
      return true;
    const auto* fate = activeFate( state, pMob->getFateId() );
    return fate && fate->inRange( visitor ) && visitor.getEffectiveLevel() <= fate->config().syncLevel;
  }

  // Area attacks can reach visitors fighting a different enemy in this FATE.
  bool incomingFateEnemy( const Population& state, Entity::Player& owner, const Traveller& t,
                          const Entity::BNpcPtr& pMob )
  {
    if( !t.pActor || t.departureUntil || !pMob || !pMob->getFateId() ||
        t.pActor->getFateId() != pMob->getFateId() )
      return false;
    return canFight( state, owner, *t.pActor, pMob );
  }

  void ride( Entity::Player& actor, bool mounted )
  {
    if( !!actor.getCurrentMount() == mounted )
      return;
    if( actor.isAlive() )
      actor.setStatus( mounted ? Common::ActorStatus::Mounted : Common::ActorStatus::Idle );
    actor.setMount( mounted ? 1 : 0 );
  }

  void face( Entity::Player& owner, Traveller& t, const Position& point )
  {
    const auto delta = point - t.pActor->getPos();
    t.pActor->setRot( std::atan2( delta.x, delta.z ) );
    Common::Service< WorldServer >::ref().queueForPlayer( owner.getCharacterId(),
        OfflinePartyDetail::moveCompanion( *t.pActor, t.pActor->getPos(), 0.f ) );
  }

  void setAway( Entity::Player& owner, Traveller& t, bool away )
  {
    t.away = away;
    t.pActor->setOnlineStatusCustomMask( away ? 1ULL << static_cast< uint8_t >( Common::OnlineStatus::AwayfromKeyboard ) : 0 );
    Network::Util::Packet::sendActorControl( owner, t.pActor->getId(), Network::ActorControl::SetStatusIcon,
                                             static_cast< uint8_t >( t.pActor->getOnlineStatus() ) );
  }

  void timeline( Entity::Player& owner, Traveller& t, uint16_t motion )
  {
    Network::Util::Packet::sendActorControl( owner, t.pActor->getId(), Network::ActorControl::PlayCharacterActionTimeline, motion );
  }

  void endPause( Entity::Player& owner, Traveller& t )
  {
    if( t.work )
    {
      timeline( owner, t, t.work == 236 ? 238 : 257 );
      t.work = 0;
    }
    if( t.away )
      setAway( owner, t, false );
    Entity::Emotes::leaveMode( *t.pActor, { owner.getCharacterId() } );
    t.idleUntil = 0;
  }

  void emote( Entity::Player& owner, Traveller& t, uint16_t id, uint64_t target = Common::INVALID_GAME_OBJECT_ID64 )
  {
    if( !t.pActor->getCurrentMount() )
    {
      Entity::Emotes::play( *t.pActor, { owner.getCharacterId() }, id, Entity::Emotes::MotionOnly, target );
    }
  }

  void beginHunt( Traveller& t, const Entity::BNpcPtr& enemy, uint64_t tick )
  {
    ride( *t.pActor, false );
    t.enemy = enemy;
    t.lastEnemyHp = enemy->getHp();
    t.huntUntil = tick + huntTimeoutMs;
    t.nextPlan = tick;
  }

  void syncVisitor( Entity::Player& actor, uint8_t level )
  {
    if( actor.getLevelSync() == level )
      return;

    // Keep damage and mana spent between waves when the level cap changes.
    const auto hp = actor.getHp();
    const auto mp = actor.getMp();
    const auto maxHp = actor.getMaxHp();
    const auto maxMp = actor.getMaxMp();
    actor.setLevelSync( level );
    actor.calculateStats();
    auto rescale = []( uint32_t current, uint32_t before, uint32_t after ) -> uint32_t {
      return before ? ( static_cast< uint64_t >( current ) * after + before / 2 ) / before : 0;
    };
    actor.setHp( hp ? std::max( 1u, rescale( hp, maxHp, actor.getMaxHp() ) ) : 0 );
    actor.setMp( rescale( mp, maxMp, actor.getMaxMp() ) );
  }

  bool travel( Population& state, size_t slot, const Position& goal, uint64_t tick );

  bool availableForCompany( const Traveller& t, uint64_t tick )
  {
    return t.pActor && t.pActor->isAlive() && !t.pActor->hasAction() && !t.idleUntil && !t.departureUntil &&
           !t.huntUntil && tick < t.departAt && !t.assignment.questId &&
           ( t.assignment.steps.empty() || t.assignment.steps.front().activity == Activity::Travel );
  }

  bool canTeamUp( const Population& state, const Traveller& leader, const Traveller& partner )
  {
    const auto id = leader.leader ? leader.leader : leader.pActor->getId();
    if( partner.leader )
      return partner.leader == id;
    return std::count_if( state.travellers.begin(), state.travellers.end(),
        [ id ]( const Traveller& member ) { return member.leader == id; } ) < 4;
  }

  void teamUp( Population& state, Traveller& leader, Traveller& partner, uint64_t tick, FcActivityHistory::Activity activity )
  {
    if( leader.identity && partner.identity && sameCompany( leader.identity->company, partner.identity->company ) )
      state.history.record( static_cast< uint32_t >( state.now ), leader.identity->company,
                            static_cast< uint16_t >( leader.profile + 1 ), static_cast< uint16_t >( partner.profile + 1 ), activity );
    const auto id = leader.leader ? leader.leader : leader.pActor->getId();
    leader.leader = partner.leader = id;
    leader.groupUntil = partner.groupUntil = tick + 60000;
    state.memory[ leader.profile ].friendSlot = partner.profile + 1;
    state.memory[ partner.profile ].friendSlot = leader.profile + 1;
    state.dirty = true;
  }

  // Passing adventurers can take part independently of the observer's FATE
  // director. They do not have a client, a reward context or a party slot.
  void joinFate( Population& state, size_t slot, Entity::Player& owner,
                 const std::vector< Entity::BNpcPtr >& enemies, uint64_t tick )
  {
    auto& t = state.travellers[ slot ];
    auto& actor = *t.pActor;
    if( !state.rules.combat || !state.rules.fates || state.town || tick < t.nextFateCheck ||
        tick >= t.departAt || t.assignment.questId || actor.getHp() < actor.getMaxHp() / 2 ||
        ( !t.assignment.steps.empty() && t.assignment.steps.front().activity != Activity::Travel ) )
      return;

    t.nextFateCheck = tick + 3000 + state.random() % 4000;
    Entity::BNpcPtr target;
    uint8_t sync = 0;
    float best = 0.f;
    const Fate* nearby = nullptr;
    float closest = t.identity->personality == Hunter ? 90.f : 65.f;
    for( const auto& mob : enemies )
    {
      if( !mob || !mob->getFateId() || !attackable( owner, mob ) )
        continue;
      const auto* fate = activeFate( state, mob->getFateId() );
      if( !fate || actor.getLevel() + 2 < fate->config().level )
        continue;
      if( !fate->inRange( actor ) )
      {
        const auto distance = Common::Util::distance( actor.getPos(), fate->definition.position );
        if( distance < closest )
        {
          closest = distance;
          nearby = fate;
        }
        continue;
      }

      // Spread out among nearby enemies while still allowing a shared boss.
      const auto hunters = std::count_if( state.travellers.begin(), state.travellers.end(),
                                         [ & ]( const auto& other ) { return other.enemy.lock() == mob; } );
      const float distance = Common::Util::distance( actor.getPos(), mob->getPos() );
      const float score = distance + 5.f * hunters;
      if( distance < 46.f && ( !target || score < best ) )
      {
        best = score;
        target = mob;
        sync = fate->config().syncLevel;
      }
    }
    if( !target )
    {
      if( nearby && !t.deadline && state.random() % 100 < t.identity->style().fate &&
          travel( state, slot, nearby->definition.position, tick ) )
      {
        t.assignment = {};
        t.step = 0;
        t.assignment.steps.push_back( { Activity::Travel, nearby->definition.position } );
      }
      return;
    }

    state.pNavigation->stop( slot );
    t.deadline = 0;
    t.step = 0;
    t.assignment = {};
    t.assignment.steps.push_back( { Activity::Hunt, target->getPos() } );
    actor.setFateId( target->getFateId() );
    if( actor.getLevel() > sync )
      syncVisitor( actor, sync );
    beginHunt( t, target, tick );
  }

  bool seekEnemy( Population& state, Traveller& traveller, Entity::Player& owner,
                  const std::vector< Entity::BNpcPtr >& enemies, uint32_t base, uint64_t tick, float radius = 46.f )
  {
    if( !state.rules.combat || state.town || traveller.pActor->getHp() < traveller.pActor->getMaxHp() / 2 )
      return false;

    float nearest = radius;
    Entity::BNpcPtr pTarget;
    for( const auto& pMob : enemies )
    {
      if( !attackable( owner, pMob ) || pMob->getFateId() || ( base && pMob->getBNpcBaseId() != base ) ||
          pMob->getFirstAttack().type || !static_cast< const Entity::BNpc& >( *pMob ).getHateList().empty() ||
          pMob->getLevel() > traveller.pActor->getLevel() + 1 ||
          ( !base && pMob->getLevel() + 10 < traveller.pActor->getLevel() ) ||
          Common::Util::distance( owner.getPos(), pMob->getPos() ) < 10.f ||
          std::any_of( state.travellers.begin(), state.travellers.end(), [ & ]( const auto& t ) { return t.enemy.lock() == pMob; } ) )
        continue;
      const auto distance = Common::Util::distance( traveller.pActor->getPos(), pMob->getPos() );
      if( distance < nearest )
      {
        nearest = distance;
        pTarget = pMob;
      }
    }
    if( !pTarget )
      return false;

    beginHunt( traveller, pTarget, tick );

    // Groups share targets without acquiring player party IDs or loot rights.
    if( state.rules.pairedHunts && ( traveller.leader || pTarget->getLevel() >= traveller.pActor->getLevel() ) )
    {
      size_t size = 1;
      for( size_t slot = 0; slot < state.travellers.size() && size < 4; ++slot )
      {
        auto& partner = state.travellers[ slot ];
        if( !availableForCompany( partner, tick ) || !canTeamUp( state, traveller, partner ) ||
            partner.pActor->getLevel() + 2 < pTarget->getLevel() ||
            Common::Util::distance( partner.pActor->getPos(), traveller.pActor->getPos() ) > 30.f )
          continue;
        const bool mates = sameCompany( traveller.identity->company, partner.identity->company );
        if( size >= 2 && !partner.leader && state.random() % 100 >= partner.identity->style().chat + ( mates ? 30 : 0 ) )
          continue;
        teamUp( state, traveller, partner, tick, FcActivityHistory::Activity::Hunt );
        ++size;
        state.pNavigation->stop( slot );
        partner.deadline = 0;
        partner.assignment = {};
        partner.step = 0;
        partner.assignment.steps.push_back( { Activity::Hunt, pTarget->getPos() } );
        beginHunt( partner, pTarget, tick );
        partner.nextPlan = tick + partner.identity->style().reactionMs + state.random() % 500;
      }
    }
    return true;
  }

  bool travel( Population& state, size_t slot, const Position& goal, uint64_t tick )
  {
    auto& t = state.travellers[ slot ];
    const float distance = Common::Util::distance( t.pActor->getPos(), goal );
    const bool mounted = state.mounts && distance >= 38.f && t.pActor->getLevel() >= 20 && !t.pActor->isInCombat();
    const float speed = mounted ? 9.f : state.town && distance < 25.f ? 1.9f :
                        t.identity->style().pace + ( state.random() % 6 ) * 0.1f;
    for( int attempt = 0; attempt < 5; ++attempt )
    {
      auto point = around( state, goal, 1.6f, 3.2f );
      if( state.pNavigation->walkTo( slot, point, speed, t.destination ) )
      {
        ride( *t.pActor, mounted );
        t.deadline = tick + 10000 + static_cast< uint64_t >( 2200.f * distance / speed );
        return true;
      }
    }
    return false;
  }

  void recordDeparture( Population& state, const Traveller& t, uint16_t territory, bool duty )
  {
    auto& m = state.memory[ t.profile ];
    m.zone = nextZone( territory, t.profile + m.errands++ );
    m.returnAfter = state.now + ( duty ? 600 : 35 );
    state.dirty = true;
  }

  void depart( Population& state, Traveller& t, Entity::Player& owner, uint64_t tick, bool duty )
  {
    recordDeparture( state, t, owner.getTerritoryTypeId(), duty );
    t.departureUntil = tick + 1400;
    Common::Service< WorldServer >::ref().queueForPlayer( owner.getCharacterId(),
        OfflinePartyDetail::companionDeparture( t.pActor->getId(), owner.getTerritoryTypeId() ) );
  }

  void plan( Population& state, size_t slot, Entity::Player& owner, const std::vector< Entity::BNpcPtr >& enemies, uint64_t tick )
  {
    auto& t = state.travellers[ slot ];
    const auto& from = t.pActor->getPos();
    const auto& style = t.identity->style();
    const auto key = t.identity->company;
    const auto focus = fcIsActive( key, state.now / 3600 % 24 ) ? FC_PROFILES[ key ].focus : CompanyFocus::None;
    t.nextPlan = tick + 1600 + style.reactionMs;
    if( !t.assignment.steps.empty() )
    {
      auto& goal = t.assignment.steps[ t.step ];
      if( goal.activity == Activity::Hunt && seekEnemy( state, t, owner, enemies, goal.enemy, tick ) )
        return;
      if( travel( state, slot, goal.position, tick ) )
        return;
      t.assignment = {};
    }

    t.step = 0;
    const bool departing = tick >= t.departAt;
    if( t.leader && t.leader != t.pActor->getId() && !departing )
    {
      for( const auto& leader : state.travellers )
      {
        if( !leader.pActor || leader.pActor->getId() != t.leader || !leader.pActor->isAlive() || leader.departureUntil )
          continue;
        auto point = leader.deadline ? leader.destination : leader.pActor->getPos();
        if( Common::Util::distance( from, point ) > 8.f && travel( state, slot, point, tick ) )
          t.assignment.steps.push_back( { Activity::Travel, point } );
        return;
      }
      t.leader = 0;
    }
    if( !state.area.duties.empty() && ( departing || state.random() % 100 < style.duty + ( focus == CompanyFocus::Dungeons ? 15 : 0 ) ) )
    {
      for( const auto& duty : state.area.duties )
      {
        const auto& destination = duty.steps.front().position;
        if( t.pActor->getEffectiveLevel() < duty.level || Common::Util::distance( from, destination ) > 80.f ||
            !travel( state, slot, destination, tick ) )
          continue;

        t.assignment = duty;
        size_t travelling = 1;
        for( size_t i = 0; i < state.travellers.size(); ++i )
        {
          auto& partner = state.travellers[ i ];
          if( i == slot || !partner.pActor || !partner.pActor->isAlive() || partner.huntUntil || partner.idleUntil || partner.departureUntil ||
              !partner.assignment.steps.empty() || !canTeamUp( state, t, partner ) || partner.pActor->getEffectiveLevel() < duty.level ||
              Common::Util::distance( from, partner.pActor->getPos() ) > 20.f )
            continue;
          if( travel( state, i, destination, tick ) )
          {
            partner.assignment = duty;
            partner.step = 0;
            teamUp( state, t, partner, tick, FcActivityHistory::Activity::Meeting );
            if( ++travelling == 4 )
              break;
          }
        }
        return;
      }
    }
    if( !departing && seekEnemy( state, t, owner, enemies, 0, tick, 8.f ) )
    {
      t.assignment.steps.push_back( { Activity::Hunt, t.enemy.lock()->getPos() } );
      return;
    }
    if( !departing && state.random() % 100 < style.quest + ( focus == CompanyFocus::Exploration ? 15 : focus == CompanyFocus::Mentoring ? 10 : 0 ) )
    {
      std::vector< const Assignment* > quests;
      for( const auto& quest : state.area.quests )
      {
        if( Common::Util::distance( from, quest.steps.front().position ) > 90.f ||
            !state.area.canAccept( quest.questId, *t.pActor, state.completed[ t.profile ] ) ||
            std::any_of( state.travellers.begin(), state.travellers.end(), [ & ]( const auto& other ) {
              return other.assignment.questId == quest.questId;
            } ) )
          continue;
        quests.push_back( &quest );
      }
      std::shuffle( quests.begin(), quests.end(), state.random );
      for( size_t i = 0; i < std::min< size_t >( quests.size(), 4 ); ++i )
      {
        if( travel( state, slot, quests[ i ]->steps.front().position, tick ) )
        {
          t.assignment = *quests[ i ];
          return;
        }
      }
    }
    if( !departing && state.random() % 100 < style.hunt + ( focus == CompanyFocus::Hunting ? 15 : 0 ) && seekEnemy( state, t, owner, enemies, 0, tick ) )
    {
      t.assignment.steps.push_back( { Activity::Hunt, t.enemy.lock()->getPos() } );
      return;
    }

    std::vector< Objective > options;
    for( const auto& stop : state.area.stops )
    {
      const auto d = Common::Util::distance( from, stop.position );
      if( d > 9.f && d < 115.f && ( !departing || Common::Util::distance( owner.getPos(), stop.position ) > 85.f ) )
        options.push_back( stop );
    }
    if( options.empty() || departing )
    {
      for( const auto& point : state.entrances )
      {
        const auto d = Common::Util::distance( from, point );
        if( d > 24.f && d < 110.f && ( !departing || Common::Util::distance( owner.getPos(), point ) > 85.f ) )
          options.push_back( { Activity::Travel, point } );
      }
    }
    std::shuffle( options.begin(), options.end(), state.random );
    const bool errands = state.random() % 100 < style.errand + ( focus == CompanyFocus::Crafting ? 15 : 0 );
    std::stable_partition( options.begin(), options.end(), [ & ]( const auto& goal ) {
      if( errands )
        return goal.activity == Activity::Market || goal.activity == Activity::Shop || goal.activity == Activity::Gather;
      return goal.activity == Activity::Plaza && ( t.identity->personality == Social || focus == CompanyFocus::Mentoring || focus == CompanyFocus::General );
    } );
    for( size_t i = 0; i < std::min< size_t >( options.size(), 10 ); ++i )
    {
      if( travel( state, slot, options[ i ].position, tick ) )
      {
        t.assignment.steps.push_back( options[ i ] );
        return;
      }
    }
    if( departing )
      depart( state, t, owner, tick, false );
  }


  void stopHunt( Entity::Player& owner, Traveller& t )
  {
    if( auto pEnemy = t.enemy.lock(); pEnemy && pEnemy->hateListHasActor( t.pActor ) )
      pEnemy->deaggro( t.pActor );
    t.pActor->setFateId( 0 );
    syncVisitor( *t.pActor, 0 );
    t.enemy.reset();
    t.huntUntil = 0;
    t.defeated = false;
    t.leaveCombat();
    t.pActor->changeTarget( Common::INVALID_GAME_OBJECT_ID64 );
    Network::Util::Packet::sendActorControl( owner, t.pActor->getId(), Network::ActorControl::SetBattle, 0 );
  }

  void retire( Entity::Player& owner, Population& state, size_t slot )
  {
    auto& t = state.travellers[ slot ];
    if( t.huntUntil )
      stopHunt( owner, t );
    t.cancelCast();
    t.clearEffects();
    t.pActor->clearInRangeSet();
    owner.freePlayerSpawnId( t.pActor->getId() );
    state.pNavigation->remove( slot );
    t = {};
  }

  void socialize( Population& state, Entity::Player& owner, uint64_t tick )
  {
    if( !state.rules.greetings || owner.isInCombat() || owner.isInCutscene() || !owner.isAlive() )
      return;
    auto nearby = [ & ]( const Traveller& t ) {
      return t.pActor && !t.departureUntil && !t.deadline && !t.huntUntil && !t.away && !t.work &&
             !t.pActor->hasAction() && t.pActor->isAlive() && !t.pActor->getPersistentEmote() &&
             Common::Util::distance( owner.getPos(), t.pActor->getPos() ) < 18.f &&
             state.pNavigation->hasLineOfSight( owner.getPos(), t.pActor->getPos() );
    };
    auto say = [ & ]( Traveller& t, const std::string& line ) {
      Common::Service< WorldServer >::ref().queueForPlayer( owner.getCharacterId(),
          std::make_shared< ChatPacket >( *t.pActor, Common::ChatType::Say, line ) );
    };
    if( state.replyAt && tick >= state.replyAt )
    {
      state.replyAt = 0;
      auto& speaker = state.travellers[ state.replying ];
      auto& listener = state.travellers[ state.addressed ];
      if( nearby( speaker ) && nearby( listener ) && speaker.nextPlan >= tick && listener.nextPlan >= tick )
      {
        emote( owner, speaker, 21, listener.pActor->getId() );
        say( speaker, state.answer );
      }
      return;
    }
    if( tick < state.nextGreeting || tick < state.nextConversation || state.replyAt )
      return;
    state.nextConversation = tick + 3000;
    for( size_t i = 0; i < state.travellers.size(); ++i )
    {
      auto& a = state.travellers[ i ];
      if( !nearby( a ) || a.greeted || state.random() % 100 >= a.identity->style().chat )
        continue;
      auto& memory = state.memory[ a.profile ];
      const auto& pos = a.pActor->getPos();
      if( Common::Util::distance( pos, owner.getPos() ) < 8.f )
      {
        face( owner, a, owner.getPos() );
        emote( owner, a, memory.goodwill ? 5 : 16, owner.getId() );
        say( a, memory.goodwill ? "Good to see you again! Thanks for the help last time." :
                !a.identity->greeting.empty() ? a.identity->greeting :
                state.town ? "Enjoying the city?" : "Safe travels!" );
        a.nextPlan = std::max( a.nextPlan, tick + 3000 );
      }
      else
      {
        auto it = std::find_if( state.travellers.begin(), state.travellers.end(), [ & ]( const Traveller& b ) {
          return &a != &b && nearby( b ) && Common::Util::distance( pos, b.pActor->getPos() ) < 6.f &&
                 state.pNavigation->hasLineOfSight( pos, b.pActor->getPos() );
        } );
        if( it == state.travellers.end() )
          continue;
        auto& b = *it;
        face( owner, a, b.pActor->getPos() );
        face( owner, b, pos );
        emote( owner, a, 16, b.pActor->getId() );
        const bool friends = memory.friendSlot == b.profile + 1;
        const auto company = a.identity->company;
        const bool mates = sameCompany( company, b.identity->company ) && state.random() % 3 != 0;
        say( a, mates ? FC_PROFILES[ company ].greeting : friends ? "There you are! Same route as last time?" :
                state.town ? "Any luck at the markets?" : "Seen any trouble up ahead?" );
        state.answer = mates ? FC_PROFILES[ company ].reply : friends ? "Aye, lead the way." : state.town ? "Only if you count an empty purse." : "Nothing we can't handle.";
        state.replyAt = tick + 2400;
        state.addressed = i;
        state.replying = it - state.travellers.begin();
        a.nextPlan = b.nextPlan = tick + 4800;
        b.greeted = true;
        if( state.rules.pairedHunts && availableForCompany( a, tick ) && availableForCompany( b, tick ) &&
            !a.leader && !b.leader )
          teamUp( state, a, b, tick, FcActivityHistory::Activity::Meeting );
      }
      a.greeted = true;
      state.nextGreeting = tick + std::max( 10u, state.rules.greetingSeconds ) * 1000ULL;
      break;
    }
  }

  void support( Population& state, Traveller& t, Entity::Player& owner, uint64_t tick )
  {
    auto& actor = *t.pActor;
    if( !state.rules.combat || state.town || t.deadline || actor.hasAction() || tick < t.nextCare ||
        t.departureUntil || actor.getCurrentMount() || actor.getRole() != Common::Role::Healer )
      return;
    t.nextCare = tick + 750 + t.identity->style().reactionMs;
    Entity::PlayerPtr target;
    unsigned lowest = 70;
    auto consider = [ & ]( const Entity::PlayerPtr& other, bool friendInNeed ) {
      if( !other || other->getTerritoryId() != state.territory || !other->getMaxHp() ||
          other->getFateId() != actor.getFateId() || other->getBoundEncounterId() != actor.getBoundEncounterId() ||
          other->isInCutscene() || !other->isLoadingComplete() )
        return;
      unsigned percent = 100ULL * other->getHp() / other->getMaxHp();
      if( percent >= lowest || ( !friendInNeed && percent >= 38 ) ||
          Common::Util::distance( actor.getPos(), other->getPos() ) > 24.f ||
          !state.pNavigation->hasLineOfSight( actor.getPos(), other->getPos() ) ||
          ( !other->isAlive() && !Action::Resurrection::canTarget( actor, *other ) ) )
        return;
      for( const auto& healer : state.travellers )
        if( healer.pActor && healer.pActor != t.pActor && healer.pCastTarget.lock() == other &&
            ( healer.pActor->hasAction() || tick < healer.raisePendingUntil ) )
          return;
      target = other;
      lowest = percent;
    };
    for( const auto& ally : state.travellers )
      if( !ally.departureUntil )
        consider( ally.pActor, &ally == &t || ( t.leader && ally.leader == t.leader ) ||
                  ( t.identity && ally.identity && sameCompany( t.identity->company, ally.identity->company ) ) );
    consider( owner.getAsPlayer(), false );
    if( !target )
      return;

    const bool raising = !target->isAlive();
    const auto job = actor.getClass();
    const uint16_t spell = raising ? Action::Resurrection::getSpell( actor ) :
                           job == Common::ClassJob::Scholar ? 190 : job == Common::ClassJob::Astrologian ? 3594 : 120;
    if( !spell || !CompanionCombat::ready( actor, spell, t.recasts, tick ) )
      return;
    t.pCastTarget = target;
    face( owner, t, target->getPos() );
    if( !Common::Service< Manager::ActionMgr >::ref().handleTargetedAction( actor, spell, target->getId(), 0 ) )
    {
      t.pCastTarget.reset();
      return;
    }
    const auto row = Common::Service< Data::ExdData >::ref().getRow< Excel::Action >( spell );
    t.recasts[ row->data().RecastGroup ] = tick + row->data().RecastTime * 100;
    t.raisePendingUntil = tick + ( raising ? 10000 : 2500 );
    t.nextAction = t.nextCare = t.raisePendingUntil;
  }

  bool react( Population& state, size_t slot, Entity::Player& owner, Entity::BNpc& enemy, uint64_t tick )
  {
    auto& t = state.travellers[ slot ];
    auto& actor = *t.pActor;
    const auto& style = t.identity->style();
    auto cast = enemy.getCurrentAction();
    if( cast && cast->hasCastTime() && cast->isAreaAttack() && !cast->isInterrupted() )
    {
      if( t.noticedCast.lock() != cast )
      {
        t.noticedCast = cast;
        t.reactAt = tick + style.reactionMs;
        t.dodge = state.random() % 100 < style.dodge;
      }
      if( t.dodge && tick >= t.reactAt && state.pNavigation->evade( slot, actor.getPos() ) )
      {
        t.cancelCast();
        t.escaping = true;
        return true;
      }
    }
    if( t.escaping )
    {
      state.pNavigation->stop( slot );
      t.escaping = false;
    }
    if( !actor.hasAction() && actor.getHp() * 100ULL < actor.getMaxHp() * 32ULL && tick >= t.nextPotion )
    {
      actor.setHp( actor.getHp() + std::min( actor.getMaxHp() / 4, 240u ) );
      timeline( owner, t, 88 );
      Network::Util::Packet::sendHudParam( actor );
      t.nextPotion = tick + 90000;
      t.nextAction = tick + 1100;
      return true;
    }
    return false;
  }

  void fight( Population& state, size_t slot, Entity::Player& owner, Entity::BNpc& enemy, uint64_t tick )
  {
    auto& t = state.travellers[ slot ];
    auto& actor = *t.pActor;
    auto& navigation = *state.pNavigation;
    if( react( state, slot, owner, enemy, tick ) || actor.hasAction() )
      return;
    const auto job = static_cast< int >( actor.getClass() );
    const auto reach = std::min( Common::OfflineRoster::attackReach( job ), 18.f );
    if( !OfflinePartyDetail::inActionRange( actor, enemy, reach, navigation ) )
    {
      t.cancelCast();
      if( tick < t.nextPlan )
        return;
      t.nextPlan = tick + 1250;
      const auto delta = actor.getPos() - enemy.getPos();
      const auto angle = std::atan2( delta.x, delta.z );
      const auto radius = enemy.getRadius() + std::min( reach - 0.4f, 5.f );
      for( float offset : { 0.f, 0.8f, -0.8f, 1.6f, -1.6f } )
      {
        const auto& pos = enemy.getPos();
        const Position point{ pos.x + radius * std::sin( angle + offset ), pos.y, pos.z + radius * std::cos( angle + offset ) };
        if( navigation.walkTo( slot, point, 5.3f, t.destination ) )
          return;
      }
      t.huntUntil = tick;
      return;
    }

    navigation.stop( slot );
    if( actor.getStance() != Common::Stance::Active )
    {
      if( tick < t.nextPlan )
        return;
      actor.setStance( Common::Stance::Active );
      actor.changeTarget( enemy.getId() );
      Network::Util::Packet::sendActorControl( owner, actor.getId(), Network::ActorControl::SetBattle, 1 );
    }

    if( actor.hasAction() )
      return;
    const auto delta = enemy.getPos() - actor.getPos();
    actor.setRot( std::atan2( delta.x, delta.z ) );

    auto& actions = Common::Service< Manager::ActionMgr >::ref();
    if( !Common::OfflineRoster::isCaster( job ) && tick >= t.nextSwing )
    {
      if( auto pWeapon = actor.getEquippedWeapon() )
      {
        actor.autoAttack( enemy.getAsChara() );
        t.nextSwing = tick + pWeapon->getDelay();
      }
    }
    if( tick < t.nextAction || actor.hasAction() || !enemy.isAlive() )
      return;
    t.nextAction = tick + t.identity->style().reactionMs + state.random() % 230;
    const auto action = CompanionCombat::selectAttack( actor, enemy, t.recasts, tick );
    if( !action )
      return;
    auto pData = Common::Service< Data::ExdData >::ref().getRow< Excel::Action >( action );
    if( !pData || tick < t.recasts[ pData->data().RecastGroup ] )
      return;
    actions.handleTargetedAction( actor, action, enemy.getId(), 0 );
    const auto& data = pData->data();
    const auto category = static_cast< Common::ActionCategory >( data.Category );
    t.recasts[ data.RecastGroup ] = tick + Math::CalcStats::actionTimeMs( actor, category, data.RecastTime * 100 );
  }
}// namespace

bool Sapphire::World::OfflinePartyDetail::matchGuests( Entity::Player& owner, GuestParty& guests, unsigned tanks,
                                                       unsigned healers, unsigned damage, unsigned level )
{
  guests = {};
  Journal saved;
  auto it = populations.find( owner.getCharacterId() );
  if( it == populations.end() || !it->second.pNavigation )
  {
    std::ifstream in( progressPath( owner ) );
    saved.read( in );
  }
  const Journal& journal = it != populations.end() && it->second.pNavigation ? it->second : saved;
  const auto& profiles = identities();
  const auto now = Common::Util::getTimeSeconds();
  std::vector< size_t > candidates;
  for( size_t i = 0; i < rosterSize; ++i )
  {
    const auto& p = profiles[ i ];
    if( !p.name.empty() && p.name != owner.getName() && journal.memory[ i ].returnAfter <= now &&
        p.level + journal.journeys[ i ] / journeysPerLevel >= level )
      candidates.push_back( i );
  }
  // Prefer people the player has helped or met before. Rotate the remaining pool.
  auto preference = [ & ]( size_t i, uint8_t company ) {
    const auto& m = journal.memory[ i ];
    return ( m.goodwill ? 1024u : m.zone ? 512u : 0u ) + ( i * 73 + now / 300 ) % rosterSize
      + ( company && profiles[ i ].company == company ? 128u + ( company == 2 ? 64u : 0u ) : 0u );
  };
  std::sort( candidates.begin(), candidates.end(), [ & ]( auto a, auto b ) { return preference( a, 0 ) > preference( b, 0 ); } );
  uint8_t firstCompany = 0;
  for( auto i : candidates )
    if( profiles[ i ].company )
    {
      firstCompany = profiles[ i ].company;
      break;
    }
  if( firstCompany && ( now / 300 ) % 2 )
    std::sort( candidates.begin(), candidates.end(),
                [ & ]( auto a, auto b ) { return preference( a, firstCompany ) > preference( b, firstCompany ); } );
  size_t slot = 0;
  for( auto i : candidates )
  {
    const auto& p = profiles[ i ];
    OfflineRoster::Member member{ jobFor( p.job, p.level + journal.journeys[ i ] / journeysPerLevel ), p.race, true, p.name };
    auto role = OfflineRoster::effectiveRole( member );
    auto& needed = role == OfflineRoster::Tank ? tanks : role == OfflineRoster::Healer ? healers : damage;
    if( !needed )
      continue;
    if( slot == guests.members.size() )
      return false;
    --needed;
    OfflineRoster::applyDefaults( member );
    guests.members[ slot ] = member;
    guests.identities[ slot ] = static_cast< uint16_t >( i + 1 );
    ++slot;
  }
  return !tanks && !healers && !damage;
}

void Sapphire::World::OfflinePartyDetail::rememberGuests( Entity::Player& owner, const GuestParty& guests )
{
  Journal journal;
  std::ifstream in( progressPath( owner ) );
  journal.read( in );
  in.close();
  for( auto id : guests.identities )
    if( id && id <= rosterSize )
      ++journal.memory[ id - 1 ].goodwill;
  persist( progressPath( owner ), journal.write() );
  FcActivityHistory history;
  std::ifstream fcIn( progressPath( owner ) + ".fc" );
  history.read( fcIn );
  fcIn.close();
  const auto& profiles = identities();
  for( size_t a = 0; a < guests.identities.size(); ++a )
  {
    if( !guests.identities[ a ] || guests.identities[ a ] > rosterSize )
      continue;
    for( size_t b = a + 1; b < guests.identities.size(); ++b )
    {
      if( !guests.identities[ b ] || guests.identities[ b ] > rosterSize )
        continue;
      auto company = profiles[ guests.identities[ a ] - 1 ].company;
      if( company && company == profiles[ guests.identities[ b ] - 1 ].company )
        history.record( Common::Util::getTimeSeconds(), company, guests.identities[ a ], guests.identities[ b ],
                        FcActivityHistory::Activity::Duty );
    }
  }
  persist( progressPath( owner ) + ".fc", history.write() );
}

bool LivingWorld::companyInfo( Entity::Player& owner, const std::string& tag, bool history )
{
  const auto wanted = Common::OfflineRoster::key( tag );
  const CompanyView* fc = nullptr;
  uint8_t fcKey = 0;
  for( uint8_t key = 1; key <= 6; ++key )
  {
    if( const auto* candidate = directory().companies.view( key ) )
    {
      if( Common::OfflineRoster::key( candidate->tag ) == wanted )
      {
        fc = candidate;
        fcKey = key;
        break;
      }
    }
  }

  if( !fc )
  {
    Network::Util::Packet::sendChat( owner, Common::ChatType::SystemMessage,
      "No company bears the tag <" + tag + ">." );
    return false;
  }

  std::ostringstream text;
  text << fc->name << " <" << fc->tag << "> - \"" << fc->motto << "\" (rank "
       << unsigned( fc->rank ) << ", " << fc->members.size() << " members)";
  text << "\nMaster: " << fc->master;
  if( fc->members.size() > 1 )
  {
    text << "\nOfficers: " << identities()[ fc->members[ 1 ] - 1 ].name;
    if( fc->members.size() > 2 )
      text << ", " << identities()[ fc->members[ 2 ] - 1 ].name;
  }

  const auto& profile = FC_PROFILES[ fcKey ];
  text << "\nActive " << std::setfill( '0' ) << std::setw( 2 ) << unsigned( profile.activeHourBegin )
       << ":00-" << std::setw( 2 ) << unsigned( profile.activeHourEnd )
       << ":00 UTC, recruits level " << unsigned( profile.recruitMinLevel ) << "+";

  static constexpr const char* focuses[] = { "", "Exploration", "Dungeons", "Crafting", "Hunting", "Mentoring", "General" };
  text << "\nFocus " << focuses[ static_cast< unsigned >( profile.focus ) ];

  if( history )
  {
    std::deque< FcActivityHistory::Entry > entries;
    const auto population = populations.find( owner.getCharacterId() );
    if( population != populations.end() )
    {
      entries = population->second.history.recent();
    }
    else
    {
      FcActivityHistory loaded;
      std::ifstream input( progressPath( owner ) + ".fc" );
      loaded.read( input );
      entries = loaded.recent();
    }

    size_t shown = 0;
    for( auto entry = entries.rbegin(); entry != entries.rend() && shown < 4; ++entry )
    {
      if( entry->company != fcKey
          || !entry->firstSlot || entry->firstSlot > identities().size()
          || !entry->secondSlot || entry->secondSlot > identities().size() )
        continue;
      text << "\n" << fcTimestamp( entry->timestamp ) << " UTC - "
           << identities()[ entry->firstSlot - 1 ].name << " and "
           << identities()[ entry->secondSlot - 1 ].name << " "
           << fcActivity( entry->activity ) << ".";
      ++shown;
    }
  }

  std::istringstream lines( text.str() );
  for( std::string line; std::getline( lines, line ); )
    Network::Util::Packet::sendChat( owner, Common::ChatType::SystemMessage, line );
  return true;
}

bool LivingWorld::reservedCompanyName( const std::string& name )
{
  const auto wanted = Common::OfflineRoster::key( name );
  for( uint8_t key = 1; key <= 6; ++key )
  {
    if( const auto* company = directory().companies.view( key ) )
    {
      if( Common::OfflineRoster::key( company->name ) == wanted )
        return true;
    }
  }
  return false;
}

bool LivingWorld::isVisitor( uint32_t id )
{
  return id >= firstVisitorId && id < firstVisitorId + rosterSize && Common::isOfflineSession();
}

// Local actor ids are reused across observers. Resolve only the actor currently
// spawned for this observer, without registering a visitor as a logged-in player.
static Entity::PlayerPtr resolveLocal( const Entity::Player& owner, uint32_t entityId, uint64_t characterId, uint16_t& slot )
{
  slot = 0;

  const bool hasEntityId = entityId != 0 && entityId != Common::INVALID_GAME_OBJECT_ID;
  const bool hasCharacterId = characterId != 0;
  if( !hasEntityId && !hasCharacterId )
    return nullptr;

  auto matches = [&]( const Entity::Player& actor )
  {
    if( actor.getTerritoryId() != owner.getTerritoryId() )
      return false;
    if( hasEntityId && actor.getId() != entityId )
      return false;
    if( hasCharacterId && actor.getCharacterId() != characterId )
      return false;
    return true;
  };

  if( auto it = populations.find( owner.getCharacterId() ); it != populations.end() )
  {
    const auto& population = it->second;
    if( auto pObserver = population.observer.lock(); pObserver.get() == &owner )
    {
      for( const auto& traveller : population.travellers )
      {
        if( traveller.departureUntil )
          continue;
        if( !traveller.identity || !traveller.pActor )
          continue;
        if( !matches( *traveller.pActor ) )
          continue;
        slot = static_cast< uint16_t >( traveller.profile + 1 );
        return traveller.pActor;
      }
    }
  }

  if( auto it = OfflinePartyDetail::rosters.find( owner.getCharacterId() ); it != OfflinePartyDetail::rosters.end() )
  {
    const auto& roster = it->second;
    if( auto pOwner = roster.pOwner.lock(); pOwner.get() == &owner )
    {
      const auto& companions = roster.companions;
      for( size_t i = 0; i < companions.size(); ++i )
      {
        const auto& companion = companions[ i ];
        if( !companion.visible || companion.departureUntil || !companion.pActor )
          continue;
        if( !matches( *companion.pActor ) )
          continue;
        slot = roster.guestsActive ? roster.guests.identities[ i ] : 0;
        return companion.pActor;
      }
    }
  }

  return nullptr;
}

const AdventurerLife::CompanyView* LivingWorld::companyForSlot( uint16_t slot )
{
  const auto& data = directory();
  return data.companies.view( data.companies.company( slot, data.profiles ) );
}

AdventurerLife::Enlistment LivingWorld::enlistment( uint16_t slot )
{
  return directory().companies.enlistment( slot );
}

const AdventurerLife::CompanyView* LivingWorld::companyProfile( const Entity::Player& owner, uint32_t entityId, uint64_t characterId )
{
  uint16_t slot = 0;

  if( !resolveLocal( owner, entityId, characterId, slot ) )
    return nullptr;

  return companyForSlot( slot );
}

Entity::PlayerPtr LivingWorld::findByCharacterId( const Entity::Player& owner, uint64_t characterId )
{
  uint16_t slot = 0;
  return resolveLocal( owner, 0, characterId, slot );
}

Entity::PlayerPtr LivingWorld::inspect( const Entity::Player& owner, uint32_t entityId )
{
  uint16_t slot = 0;

  return resolveLocal( owner, entityId, 0, slot );
}

void LivingWorld::setCompanyTag( uint8_t ( &tag )[ 6 ], uint16_t slot )
{
  std::memset( tag, 0, sizeof( tag ) );
  if( const auto* fc = companyForSlot( slot ) )
    std::memcpy( tag, fc->tag.data(), std::min( fc->tag.size(), sizeof( tag ) - 1 ) );
}

void LivingWorld::addActionTargets( Entity::Chara& source, std::set< Entity::GameObjectPtr >& targets )
{
  if( !source.isBattleNpc() && !source.isPlayer() )
    return;
  const auto pSource = source.getAsBNpc();
  for( const auto& [ id, state ] : populations )
  {
    if( source.getTerritoryId() != state.territory )
      continue;
    auto pOwner = state.observer.lock();
    for( const auto& t : state.travellers )
    {
      auto pEnemy = t.enemy.lock();
      if( !t.pActor || t.departureUntil )
        continue;
      if( pOwner.get() == &source && source.getTargetId() == t.pActor->getId() )
        targets.insert( t.pActor );
      if( t.pActor.get() == &source )
      {
        if( auto ally = t.pCastTarget.lock() )
          targets.insert( ally );
        if( pEnemy )
          targets.insert( pEnemy );
      }
      else if( pEnemy.get() == &source && pEnemy->hateListHasActor( t.pActor ) )
        targets.insert( t.pActor );
      else if( pSource && pOwner && pOwner->getTerritoryId() == state.territory &&
               incomingFateEnemy( state, *pOwner, t, pSource ) )
        targets.insert( t.pActor );
    }
  }
}

bool LivingWorld::canResolveAction( Entity::Chara& source, Entity::Chara& target )
{
  const auto pSource = source.getAsBNpc();
  for( const auto& [ id, state ] : populations )
  {
    auto pOwner = state.observer.lock();
    if( !pOwner || pOwner->getTerritoryId() != state.territory )
      continue;
    if( source.isPlayer() && target.isPlayer() && &source != &target )
    {
      auto visible = [ & ]( Entity::Chara& member ) {
        return &member == pOwner.get() || std::any_of( state.travellers.begin(), state.travellers.end(),
            [ & ]( const auto& t ) { return !t.departureUntil && t.pActor.get() == &member; } );
      };
      if( !visible( source ) || !visible( target ) || source.getFateId() != target.getFateId() ||
          source.getBoundEncounterId() != target.getBoundEncounterId() )
        continue;
      if( pOwner.get() == &source )
        return true;
      return std::any_of( state.travellers.begin(), state.travellers.end(), [ & ]( const auto& t ) {
        return t.pActor.get() == &source && t.pCastTarget.lock().get() == &target;
      } );
    }
    for( const auto& t : state.travellers )
    {
      if( !t.pActor || ( t.pActor.get() != &source && t.pActor.get() != &target ) )
        continue;
      auto pEnemy = t.enemy.lock();
      if( &source == &target && t.pCastTarget.lock() == t.pActor )
        return source.isAlive();
      if( canFight( state, *pOwner, *t.pActor, pEnemy ) &&
          ( &source == &target || pEnemy.get() == &target || pEnemy.get() == &source ) )
        return true;
      return t.pActor.get() == &target && incomingFateEnemy( state, *pOwner, t, pSource );
    }
  }
  return false;
}

void LivingWorld::credit( Entity::Player& visitor, Entity::BNpc& mob )
{
  for( auto& [ id, state ] : populations )
  {
    for( auto& t : state.travellers )
    {
      if( t.pActor && t.pActor->isAlive() && t.enemy.lock().get() == &mob &&
          ( t.pActor.get() == &visitor || mob.hateListHasActor( t.pActor ) ) )
      {
        if( !t.defeated )
          if( auto owner = state.observer.lock(); owner && mob.hateListHasActor( owner ) )
          {
            ++state.memory[ t.profile ].goodwill;
            state.dirty = true;
          }
        t.defeated = true;
      }
    }
  }
}


void LivingWorld::update( Entity::Player& owner, uint64_t tickCount )
{
  const auto& rules = OfflineRules::get().visitors;
  if( rules.townLimit || rules.fieldLimit )
    simulate( owner, tickCount, rules );
}

void LivingWorld::logout( Entity::Player& owner )
{
  auto it = populations.find( owner.getCharacterId() );
  if( it == populations.end() )
    return;

  for( size_t i = 0; i < maxVisitors; ++i )
  {
    if( it->second.travellers[ i ].pActor )
      retire( owner, it->second, i );
  }
  save( owner, it->second );
  populations.erase( it );
}

Entity::PlayerPtr LivingWorld::visitor( const Entity::Player& owner, size_t slot )
{
  auto it = populations.find( owner.getCharacterId() );
  return it == populations.end() || slot >= maxVisitors ? nullptr : it->second.travellers[ slot ].pActor;
}

void LivingWorld::simulate( Entity::Player& owner, uint64_t tickCount, const VisitorRules& rules )
{
  const bool enabled = rules.townLimit || rules.fieldLimit;
  auto it = populations.find( owner.getCharacterId() );
  if( it != populations.end() && ( !enabled || it->second.territory != owner.getTerritoryId() ) )
    logout( owner );
  if( !enabled || !owner.isConnected() || !owner.isLoadingComplete() )
    return;

  auto& state = populations[ owner.getCharacterId() ];
  if( !state.territory )
  {
    state.rules = rules;
    enter( owner, state, tickCount );
  }
  const auto population = state.town ? rules.townLimit : rules.fieldLimit;
  if( !state.pNavigation )
    return;

  if( tickCount >= state.nextBackground )
  {
    state.now = Common::Util::getTimeSeconds();
    state.nextBackground = tickCount + 30000;
    for( size_t i = 0; i < rosterSize; ++i )
    {
      if( state.memory[ i ].nextTrip && std::none_of( state.travellers.begin(), state.travellers.end(),
              [ i ]( const auto& t ) { return t.pActor && t.profile == i; } ) )
      {
        const auto trips = state.advance( i, state.now, rules.growth );
        if( !trips )
          continue;
        const auto level = std::min< uint32_t >( Common::MAX_PLAYER_LEVEL, identities()[ i ].level + state.journeys[ i ] / journeysPerLevel );
        for( unsigned trip = 0; trip < trips; ++trip )
          if( !AdventurerTasks::advanceStory( i, level, rules, state.completed[ i ] ) )
            break;
      }
    }
  }

  const auto& origin = owner.getPos();
  auto& navigation = *state.pNavigation;
  std::vector< CompanionNavigation::Obstacle > obstacles{ { origin, 0.4f } };
  const auto enemies = OfflineParty::nearbyEnemies( owner );
  std::vector< std::weak_ptr< Action::Action > > hazards;
  for( const auto& pMob : enemies )
  {
    if( pMob && pMob->isAlive() && pMob->getTerritoryId() == state.territory )
    {
      obstacles.push_back( { pMob->getPos(), pMob->getRadius() } );
      if( auto cast = pMob->getCurrentAction(); cast && cast->hasCastTime() && cast->isAreaAttack() && !cast->isInterrupted() )
        hazards.emplace_back( cast );
    }
  }
  navigation.update( tickCount, std::move( obstacles ), std::move( hazards ) );

  const auto& profiles = identities();
  auto& server = Common::Service< WorldServer >::ref();
  for( size_t i = 0; i < maxVisitors; ++i )
  {
    auto& t = state.travellers[ i ];
    auto& pActor = t.pActor;
    Position position{};
    if( i >= population )
    {
      if( pActor )
        retire( owner, state, i );
      continue;
    }
    if( !pActor )
    {
      if( tickCount < t.nextPlan )
        continue;
      const bool arriving = t.nextPlan != 0;
      // Keep limits as caps. Quiet hours and remote areas have longer gaps between arrivals.
      const unsigned hour = state.now / 3600 % 24;
      const auto chance = state.town ? 90 : enemies.size() < 5 ? 46 : 72;
      if( arriving && i && state.random() % 100 >= chance - ( hour < 6 ? 23 : 0 ) )
      {
        t.nextPlan = tickCount + 9000;
        continue;
      }
      t.nextPlan = tickCount + 4000;
      const auto index = chooseProfile( state, profiles, owner, enemies );
      if( index == rosterSize || !place( state, i, origin, arriving, position ) )
        continue;

      t.profile = index;
      t.identity = &profiles[ index ];
      const auto& profile = profiles[ index ];
      const auto level = std::min< uint32_t >( Common::MAX_PLAYER_LEVEL, profile.level + state.journeys[ index ] / journeysPerLevel );
      pActor = OfflineParty::createAdventurer( owner, firstVisitorId + index, profile.name, profile.race, jobFor( profile.job, level ), level );
      const auto slot = static_cast< uint16_t >( index + 1 );
      OfflineParty::setEnlistment( *pActor, slot );
      pActor->setTerritoryId( state.territory );
      pActor->setTerritoryTypeId( owner.getTerritoryTypeId() );
      pActor->Chara::setPos( position, false );
      pActor->setRot( std::uniform_real_distribution< float >( -3.14f, 3.14f )( state.random ) );
      auto pSpawn = std::make_shared< PlayerSpawnPacket >( *pActor, owner );
      if( !owner.isActorSpawnIdValid( pSpawn->data().Index ) )
      {
        navigation.remove( i );
        pActor.reset();
        continue;
      }
      setCompanyTag( pSpawn->data().FreeCompanyTag, slot );
      if( arriving && state.random() % 3 == 0 )
        server.queueForPlayer( owner.getCharacterId(), OfflinePartyDetail::teleportSpawn( pSpawn ) );
      else
        server.queueForPlayer( owner.getCharacterId(), pSpawn );
      navigation.setActorId( i, pActor->getId() );
      auto& memory = state.memory[ index ];
      memory.zone = owner.getTerritoryTypeId();
      memory.returnAfter = 0;
      memory.nextTrip = state.now + 900 + index;
      state.recent.push_back( index );
      if( state.recent.size() > maxVisitors )
        state.recent.pop_front();
      state.dirty = true;
      t.nextPlan = tickCount + 300 + state.random() % 2200;
      t.nextJump = tickCount + 12000 + state.random() % 19000;
      t.departAt = tickCount + ( profile.awake( state.now / 3600 % 24 ) ? 75000 : 45000 ) + state.random() % 105000;
      continue;
    }

    if( t.departureUntil )
    {
      if( tickCount >= t.departureUntil )
      {
        retire( owner, state, i );
        t.nextPlan = tickCount + 5000 + state.random() % 11000;
      }
      continue;
    }

    if( !navigation.sample( i, position ) || Common::Util::distance( position, origin ) > 95.f ||
        ( tickCount >= t.departAt && !t.huntUntil && Common::Util::distance( position, origin ) > 70.f ) )
    {
      if( tickCount >= t.departAt )
        recordDeparture( state, t, owner.getTerritoryTypeId(), false );
      retire( owner, state, i );
      t.nextPlan = tickCount + 3500 + state.random() % 8500;
      continue;
    }

    if( !pActor->isAlive() )
    {
      navigation.stop( i );
      if( t.huntUntil )
        stopHunt( owner, t );
      if( !t.returnAt )
      {
        endPause( owner, t );
        t.cancelCast();
        t.assignment = {};
        t.deadline = 0;
        t.returnAt = tickCount + 24000;
      }
      if( auto raise = pActor->getStatusEffectById( Action::Resurrection::PendingRaise ) )
      {
        const auto raisedBy = raise->getSrcActorId();
        if( Action::Resurrection::accept( *pActor ) )
        {
          t.returnAt = 0;
          t.nextPlan = tickCount + 9000;
          if( raisedBy == owner.getId() )
          {
            state.memory[ t.profile ].goodwill += 3;
            state.dirty = true;
            emote( owner, t, 5, owner.getId() );
          }
        }
      }
      if( t.returnAt && tickCount >= t.returnAt )
      {
        // Return locally when the observer can see the crystal. Otherwise
        // retire the actor and let the journal handle its onward journey.
        const Position* crystal = nullptr;
        float nearest = 85.f;
        for( const auto& stop : state.area.stops )
        {
          if( stop.activity != Activity::Plaza )
            continue;
          const auto distance = Common::Util::distance( stop.position, origin );
          if( distance < nearest )
          {
            nearest = distance;
            crystal = &stop.position;
          }
        }
        Position landing{};
        if( !crystal || !navigation.regroup( i, *crystal, landing ) )
        {
          depart( state, t, owner, tickCount, false );
          continue;
        }
        navigation.setActorId( i, pActor->getId() );
        t.clearEffects();
        t.returnAt = 0;
        t.leader = 0;
        t.nextPlan = tickCount + 5000;
        pActor->setStatus( Common::ActorStatus::Idle );
        pActor->resetHp();
        pActor->resetMp();
        pActor->setTp( 1000 );
        Network::Util::Packet::sendActorControl( owner, pActor->getId(), Network::ActorControl::SetStatus,
            static_cast< uint8_t >( Common::ActorStatus::Idle ) );
        server.queueForPlayer( owner.getCharacterId(), OfflinePartyDetail::teleportRegroup( *pActor, landing ) );
        Network::Util::Packet::sendHudParam( *pActor );
      }
      continue;
    }

    if( Common::Util::distance( pActor->getPos(), position ) > 0.06f )
    {
      const auto speed = navigation.getSpeed( i );
      const auto rise = position.y - pActor->getPos().y;
      auto packet = OfflinePartyDetail::moveCompanion( *pActor, position, speed );
      // Animate small steps along a valid path. Never jump across blocked polygons.
      if( tickCount >= t.nextJump && t.deadline && !pActor->getCurrentMount() && speed > 3.5f && rise > 0.12f )
      {
        t.jumpUntil = tickCount + 430;
        t.nextJump = tickCount + 16000 + state.random() % 24000;
      }
      if( navigation.isFalling( i ) )
        packet->data().animationState = Common::MoveState::StartFalling;
      else if( t.jumpUntil > tickCount )
        packet->data().animationType |= Common::MoveType::Jumping;
      server.queueForPlayer( owner.getCharacterId(), packet );
    }

    const auto& profile = profiles[ t.profile ];
    pActor->update( tickCount );
    if( !pActor->isAlive() )
      continue;
    if( tickCount >= t.groupUntil )
      t.leader = 0;
    if( t.idleUntil )
    {
      if( tickCount < t.idleUntil )
      {
        if( t.work && tickCount >= t.nextWork )
        {
          timeline( owner, t, t.work == 236 ? 239 : 258 );
          t.nextWork = tickCount + 3100;
        }
        continue;
      }
      endPause( owner, t );
    }
    if( !t.huntUntil && !pActor->hasAction() && ( t.deadline || tickCount >= t.nextPlan ) )
      joinFate( state, i, owner, enemies, tickCount );
    support( state, t, owner, tickCount );
    if( !t.huntUntil && pActor->hasAction() )
      continue;
    if( t.huntUntil )
    {
      auto pEnemy = t.enemy.lock();
      // Only time out stalled fights. Shared bosses can take longer than a minute.
      if( pEnemy && pEnemy->getHp() < t.lastEnemyHp )
      {
        t.lastEnemyHp = pEnemy->getHp();
        t.huntUntil = tickCount + huntTimeoutMs;
      }
      // A wounded lone traveller breaks away when outnumbered.
      if( !t.defeated && !t.leader && !pActor->getFateId() && t.nextPotion > tickCount &&
          pActor->getHp() * 6 < pActor->getMaxHp() && pActor->getActorIdToHateSlotMap().size() > 1 )
      {
        const auto refuge = around( state, position, 12.f, 21.f );
        stopHunt( owner, t );
        t.assignment = {};
        t.step = 0;
        if( travel( state, i, refuge, tickCount ) )
          t.assignment.steps.push_back( { Activity::Travel, refuge } );
        t.nextPlan = tickCount + 8000;
        continue;
      }
      if( !t.defeated && tickCount < t.huntUntil && canFight( state, owner, *pActor, pEnemy ) )
      {
        fight( state, i, owner, *pEnemy, tickCount );
        continue;
      }
      const bool killed = t.defeated;
      if( killed && pActor->getFateId() )
        t.nextFateCheck = tickCount;
      stopHunt( owner, t );
      navigation.stop( i );
      t.nextPlan = tickCount + 1500 + state.random() % 2000;
      if( !killed )
      {
        t.assignment = {};
        continue;
      }
      if( pActor->getHp() * 2 < pActor->getMaxHp() )
      {
        emote( owner, t, 50 );
        t.idleUntil = t.nextPlan = tickCount + 8500;
      }
      else if( pEnemy && ( pEnemy->getRank() || pEnemy->getLevel() >= pActor->getLevel() ) && state.random() % 6 == 0 )
        emote( owner, t, 6 );
      if( --t.assignment.steps[ t.step ].count )
        continue;
      ++t.step;
    }
    else if( t.deadline )
    {
      const bool arrived = Common::Util::distance( position, t.destination ) < 1.f;
      if( !arrived && tickCount < t.deadline )
        continue;

      navigation.stop( i );
      t.deadline = 0;
      ride( *pActor, false );
      t.nextPlan = tickCount + 1200 + state.random() % 2600;
      const auto& goal = t.assignment.steps[ t.step ];
      if( !arrived || goal.activity == Activity::Hunt )
      {
        if( !arrived || !seekEnemy( state, t, owner, enemies, goal.enemy, tickCount ) )
          t.assignment = {};
        continue;
      }

      if( goal.activity == Activity::Duty )
      {
        depart( state, t, owner, tickCount, true );
        continue;
      }
      if( goal.activity != Activity::Travel )
      {
        face( owner, t, goal.position );
        const bool market = goal.activity == Activity::Shop || goal.activity == Activity::Market;
        const bool gather = goal.activity == Activity::Gather;
        t.nextPlan += market ? 10000 : 4000;
        if( gather || ( market && profile.personality == Artisan ) )
        {
          // 3.3 ActionTimeline start, normal stroke and end. No inventory operations.
          t.work = gather ? 255 : 236;
          t.nextWork = tickCount + 1800;
          t.nextPlan = tickCount + 9500;
          timeline( owner, t, t.work );
        }
        else if( goal.activity == Activity::Plaza && pActor->getClass() == Common::ClassJob::Bard )
        {
          timeline( owner, t, 1010 ); // ARR bow-harp sequence.
          t.nextPlan += 5500;
        }
        else if( goal.activity == Activity::Plaza && state.random() % 3 == 0 )
        {
          emote( owner, t, 50 );
          t.nextPlan += 14000;
          if( state.random() % 4 == 0 )
          {
            setAway( owner, t, true );
            t.nextPlan += 21000;
          }
        }
        else if( goal.activity == Activity::Inspect || profile.personality == Explorer )
          emote( owner, t, 22 );
        else if( market )
          emote( owner, t, 39 );
        t.idleUntil = t.nextPlan;
      }
      ++t.step;
    }

    if( !t.assignment.steps.empty() && t.step == t.assignment.steps.size() )
    {
      const auto quest = t.assignment.questId;
      if( quest )
        state.completed[ t.profile ].insert( quest );
      if( quest || ( rules.growth && t.assignment.steps.back().activity == Activity::Hunt ) )
      {
        auto& journeys = state.journeys[ t.profile ];
        if( rules.growth )
          ++journeys;
        state.dirty = true;
        if( rules.growth && journeys % journeysPerLevel == 0 && pActor->getLevel() < Common::MAX_PLAYER_LEVEL )
        {
          const auto previous = pActor->getLevel();
          const auto job = jobFor( profile.job, previous + 1 );
          if( job != static_cast< uint8_t >( pActor->getClass() ) )
            pActor->setClassJob( static_cast< Common::ClassJob >( job ) );
          pActor->setLevel( previous + 1 );
          OfflineParty::refreshStats( *pActor, t.gear );
          server.queueForPlayer( owner.getCharacterId(), std::make_shared< ModelEquipPacket >( *pActor ) );
          Network::Util::Packet::sendActorControl( owner, pActor->getId(), Network::ActorControl::LevelUpEffect,
                                                   job, pActor->getLevel(), previous );
        }
        save( owner, state );
      }
      t.assignment = {};
    }

    if( !t.deadline && tickCount >= t.nextPlan )
      plan( state, i, owner, enemies, tickCount );
  }
  socialize( state, owner, tickCount );
}
