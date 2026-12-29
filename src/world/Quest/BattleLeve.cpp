#include "BattleLeve.h"

#include <Actor/Player.h>
#include <Actor/BNpc.h>
#include <Encounter/Encounter.h>
#include <Event/EventDefs.h>
#include <Event/Director.h>
#include <AI/Controller/Controller.h>
#include <Manager/ActionMgr.h>
#include <Manager/WarpMgr.h>
#include <Navi/NaviProvider.h>
#include <Exd/ExdData.h>
#include <Manager/EventMgr.h>
#include <Manager/TerritoryMgr.h>
#include <Manager/PlayerMgr.h>
#include <xiv_offline/OfflineMode.h>
#include <xiv_offline/OfflineRules.h>
#include <Util/Util.h>
#include <sstream>
#include <Network/Util/PacketUtil.h>
#include <Territory/Territory.h>
#include <Util/UtilMath.h>
#include <Service.h>
#include <fstream>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <Network/CommonActorControl.h>
#include <Network/PacketContainer.h>
#include <Network/PacketWrappers/EventLogMessagePacket.h>
#include <Network/GamePacket.h>
#include <Network/PacketDef/Zone/ServerZoneDef.h>
#include "WorldServer.h"

namespace Sapphire::Network::Packets::WorldPackets::Server
{
  // 3.3 after_login.xml, in order between the quest list and grand company data.
  struct FFXIVIpcGuildleves : FFXIVIpcBasePacket< Guildleves >
  {
    std::array< Sapphire::World::LeveEntry, 16 > slots;
  };

  struct FFXIVIpcGuildleve : FFXIVIpcBasePacket< Guildleve >
  {
    uint8_t slot;
    uint8_t padding[3];
    Sapphire::World::LeveEntry entry;
    uint8_t tail[2];
  };
  static_assert( sizeof( FFXIVIpcGuildleve ) == 16 );

  struct FFXIVIpcLeveCompleteFlags : FFXIVIpcBasePacket< LeveCompleteFlags >
  {
    std::array< uint8_t, 200 > completed;
  };

  struct FFXIVIpcLeveAllowances : FFXIVIpcBasePacket< LeveAllowances >
  {
    uint32_t lastRefresh;
    uint8_t balance;
    uint8_t padding[ 11 ];
  };

  static_assert( sizeof( FFXIVIpcGuildleves ) == 160 );
  static_assert( sizeof( FFXIVIpcLeveCompleteFlags ) == 200 );
  static_assert( sizeof( FFXIVIpcLeveAllowances ) == 16 );
}

namespace Sapphire::World
{
  LeveEntry* LeveJournal::find( uint16_t id )
  {
    for( auto& slot : slots )
      if( slot.id == id )
        return &slot;
    return nullptr;
  }

  bool LeveJournal::refresh( uint32_t now )
  {
    const auto boundary = now - now % Period;
    if( boundary <= lastRefresh )
      return false;
    // The first grant is one period. Advance the clock even at the cap.
    const auto periods = lastRefresh ? ( boundary - lastRefresh ) / Period : 1u;
    allowances = static_cast< uint8_t >( std::min< uint32_t >( Limit, allowances + periods * 3 ) );
    lastRefresh = boundary;
    return true;
  }

  bool LeveJournal::hasCompleted( uint16_t id ) const
  {
    return id && id / 8 < completed.size() && ( completed[ id / 8 ] & ( 0x80 >> ( id % 8 ) ) );
  }

  void LeveJournal::markComplete( uint16_t id )
  {
    if( id && id / 8 < completed.size() )
      completed[ id / 8 ] |= 0x80 >> ( id % 8 );
  }

  std::vector< uint8_t > LeveJournal::saveSlots() const
  {
    std::vector< uint8_t > bytes( sizeof( slots ) );
    std::memcpy( bytes.data(), slots.data(), bytes.size() );
    return bytes;
  }

  void LeveJournal::load( const std::vector< uint8_t >& entries, const std::vector< uint8_t >& history,
                          uint32_t refreshTime, uint32_t balance )
  {
    slots.fill( {} );
    completed.fill( 0 );
    if( entries.size() == sizeof( slots ) )
      std::memcpy( slots.data(), entries.data(), entries.size() );
    if( history.size() == completed.size() )
      std::copy( history.begin(), history.end(), completed.begin() );
    lastRefresh = refreshTime;
    allowances = static_cast< uint8_t >( std::min< uint32_t >( Limit, balance ) );
    for( auto& slot : slots )
    {
      if( !slot.id || slot.id / 8 >= completed.size() || find( slot.id ) != &slot ||
          ( slot.sequence != LeveEntry::Accepted && slot.sequence != LeveEntry::Active &&
            slot.sequence != LeveEntry::Failed && slot.sequence != LeveEntry::Complete ) )
        slot = {};
      // Combat actors do not survive a server restart.
      else if( slot.sequence == LeveEntry::Active )
        slot.sequence = LeveEntry::Failed;
    }
  }
}

namespace Sapphire::World::BattleLeve
{
  using namespace Network::ActorControl;
  using Network::Util::Packet::sendActorControl;
  using Network::Util::Packet::sendActorControlSelf;

  namespace
  {
    struct Target
    {
      uint32_t base;
      uint32_t name;
      uint8_t level;
    };

    struct Trial
    {
      uint32_t quest;
      uint16_t territory;
      uint8_t sequence;
      uint8_t level;
      uint32_t layout;
      uint32_t marker;
      Common::Vector3 center;
      uint8_t count;
      uint32_t seconds;
      uint32_t id;
      std::string name;
      uint32_t base;
      uint32_t enemy;
      uint32_t exp;
      uint32_t gil;
      std::vector< Target > targets;
      std::string directions;
      std::string turnIn;
      uint32_t assignment;
      std::vector< uint32_t > route;
      uint32_t wantedLayout;
    };

    const std::vector< Trial >& trials()
    {
      static const auto definitions = [] {
        std::vector< Trial > rows;
        std::ifstream input( "data/battleLeves.json" );
        if( !input )
          return rows;
        const auto data = nlohmann::json::parse( input );
        for( const auto& row : data )
        {
          const auto& pos = row.at( "center" );
          Trial trial{ row.at( "quest" ), row.at( "territory" ), row.at( "sequence" ), row.at( "level" ),
                       row.at( "layout" ), row.at( "marker" ), { pos.at( 0 ), pos.at( 1 ), pos.at( 2 ) },
                       row.at( "count" ), row.at( "seconds" ), row.at( "leve" ),
                       row.value( "name", std::string{} ), row.value( "base", 0u ), row.value( "enemy", 0u ),
                       row.value( "exp", 0u ), row.value( "gil", 0u ), {},
                       row.value( "directions", std::string{} ), row.value( "turnIn", std::string{} ),
                       row.at( "assignment" ), row.value( "route", std::vector< uint32_t >{} ),
                       row.value( "wantedLayout", 0u ) };
          if( row.contains( "targets" ) )
          {
            for( const auto& group : row.at( "targets" ) )
            {
              Target target{ group.at( "base" ), group.at( "enemy" ), group.at( "level" ) };
              const auto count = group.at( "count" ).get< uint8_t >();
              trial.targets.insert( trial.targets.end(), count, target );
            }
            if( trial.targets.size() != trial.count )
              continue;
          }
          if( trial.id && trial.id < 1600 && trial.count && trial.count <= 8 && trial.seconds )
            rows.push_back( trial );
        }
        return rows;
      }();
      return definitions;
    }

    struct Guide
    {
      std::weak_ptr< Entity::BNpc > actor;
      std::weak_ptr< Entity::BNpc > wanted;
      std::vector< Common::Vector3 > points;
      std::vector< std::vector< Target > > waves;
      size_t next = 1;
      uint8_t percent = 0;
      bool started = false;
      bool markedDestination = false;
      uint64_t moveDeadline = 0;
      uint64_t arrived = 0;
    };

    struct Attempt
    {
      const Trial* trial;
      uint64_t expires;
      uint64_t readyDeadline;
      uint32_t startEpoch = Common::Util::getTimeSeconds();
      std::vector< Entity::BNpcPtr > staged;
      Guide guide;
      bool complete = false;
      bool warping = false;
      std::weak_ptr< Sapphire::Territory > zone;
      std::vector< std::weak_ptr< Entity::BNpc > > enemies;
      uint8_t defeated = 0;
      Event::Director director;
      uint8_t difficulty;
      bool pursuing = false;
      uint64_t returnDeadline = 0;
      uint8_t startingClass = 0;
      bool changedClass = false;
      std::array< uint64_t, 8 > nextBreath{};

      Attempt( const Trial& row, uint64_t tick, const std::shared_ptr< Sapphire::Territory >& territory, uint8_t offset )
        : trial( &row ), expires( tick + row.seconds * 1000ULL ), readyDeadline( tick + 30000 ), zone( territory ),
          director( Event::Director::BattleLeve, static_cast< uint16_t >( DirectorId ) ), difficulty( offset )
      {
      }
    };

    std::unordered_map< uint32_t, Attempt > attempts;
    constexpr float StartRadius = 12.f;
    constexpr uint32_t BentbranchTrial = 546;
    constexpr uint32_t TierneyAssignment = 393217;
    constexpr uint32_t TierneyActor = 1672782;
    constexpr uint32_t CostaAssignment = 393236;
    constexpr uint32_t CostaActor = 3999029;
    constexpr uint32_t BentbranchQuest = 65756;
    constexpr uint8_t GameStart = 0, GameResult = 1;

    void logMessage( Entity::Player& player, uint32_t message, std::initializer_list< uint32_t > args = {} )
    {
      auto packet = Network::Packets::WorldPackets::Server::makeEventLogMessage( player.getId(), DirectorId, message, args );
      Common::Service< WorldServer >::ref().queueForPlayer( player.getCharacterId(), packet );
    }

    void updateObjectives( Entity::Player& player, Attempt& attempt )
    {
      auto& director = attempt.director;
      if( !attempt.trial->route.empty() )
      {
        const auto& guide = attempt.guide;
        director.setDirectorSequence( static_cast< uint8_t >( guide.started ? guide.next + 1 : 1 ) );
        director.setDirectorVar( 0, static_cast< uint8_t >( guide.points.size() - 1 ), 0 );
        director.setDirectorVar( 1, guide.percent );
        if( player.isDirectorInitialized() )
          director.sendDirectorVars( player );
        return;
      }
      // BattleLevePursuit reads the first entry count from AH, game state
      // from EH and game sequence from EL. State 4 switches to objective 2.
      director.setDirectorSequence( attempt.pursuing ? 2 : 1 );
      director.setDirectorVar( 0, attempt.defeated, 0 );
      if( attempt.trial->id == BentbranchTrial )
        director.setDirectorVar( 4, attempt.pursuing ? 4 : 1, attempt.pursuing ? 2 : 1 );
      if( player.isDirectorInitialized() )
        director.sendDirectorVars( player );
    }

    void showLeveStart( Entity::Player& player, const Trial& trial )
    {
      const auto viewers = player.getInRangePlayerIds();
      if( viewers.empty() )
      {
        return;
      }

      sendActorControl( viewers, player.getId(), SetContentId, player.getDirectorId() );

      auto& exd = Common::Service< Data::ExdData >::ref();
      const auto leve = exd.getRow< Excel::Leve >( trial.id );
      if( !leve )
      {
        return;
      }

      // The participant plays the plate locally. Observers receive the frame first.
      const auto frame = leve->data().PlateFrameVfx;
      const auto card = leve->data().PlateDesignVfx;
      if( frame && card && exd.getRow< Excel::LeveVfx >( frame ) && exd.getRow< Excel::LeveVfx >( card ) )
      {
        sendActorControl( viewers, player.getId(), LeveStartAnim, frame, card );
      }
    }

    // The timer is anchored to the original UTC start on every sync. A
    // repeated ready signal must never extend the timer or respawn actors.
    void sync( Entity::Player& player, Attempt& attempt )
    {
      if( attempt.complete )
      {
        attempt.director.sendDirectorVars( player );
        return;
      }
      const auto& trial = *attempt.trial;
      const bool first = !player.isDirectorInitialized();
      player.setDirectorInitialized( true );
      if( first )
      {
        showLeveStart( player, trial );
        if( !trial.route.empty() )
        {
          sendActorControlSelf( player, player.getId(), AddDirectorMarker, trial.route.front() );
        }
        Common::Service< Manager::EventMgr >::ref().sendNotice( player, DirectorId, GameStart,
          { 1, 1, attempt.startEpoch, trial.seconds } );
      }
      updateObjectives( player, attempt );
      if( first )
        logMessage( player, 1357, { trial.id } );
      sendActorControlSelf( player, player.getId(), DirectorUpdate, DirectorId, 2, trial.seconds, attempt.startEpoch );
      sendActorControlSelf( player, player.getId(), SetLeveDifficulty, attempt.difficulty );
      if( auto zone = attempt.zone.lock() )
      {
        if( first && trial.wantedLayout )
          logMessage( player, 1826, { 1053 } );
        for( const auto& actor : attempt.staged )
          zone->pushActor( actor );
        attempt.staged.clear();
      }
    }

    constexpr auto LevequestUnlock = static_cast< Common::UnlockEntry >( 5 );

    bool canRegister( Entity::Player& player, const Trial& trial )
    {
      const auto role = player.getRole();
      return player.isLoadingComplete() && player.isAlive() &&
             !player.isInCombat() && !player.hasAction() && player.getLevel() >= trial.level &&
             role != Common::Role::None && role != Common::Role::Crafter && role != Common::Role::Gatherer;
    }

    bool canStart( Entity::Player& player, const Trial& trial )
    {
      return !player.isOccupiedByEvent() && canRegister( player, trial );
    }

    uint8_t savedKills( Quest& quest, const Trial& trial )
    {
      uint8_t count = 0;
      for( uint8_t i = 1; i <= trial.count; ++i )
        if( quest.getBitFlag16( i ) )
          ++count;
      return count;
    }

    void reply( Entity::Player& player, const std::string& message )
    {
      Network::Util::Packet::sendChat( player, Common::ChatType::SystemMessage, message );
    }

    void sendBalance( Entity::Player& player )
    {
      using namespace Network::Packets;
      auto packet = makeZonePacket< WorldPackets::Server::FFXIVIpcLeveAllowances >( player.getId() );
      const auto& journal = player.getLeveJournal();
      packet->data() = {};
      packet->data().lastRefresh = journal.lastRefresh;
      packet->data().balance = journal.allowances;
      Common::Service< WorldServer >::ref().queueForPlayer( player.getCharacterId(), packet );
    }

    void sendSlot( Entity::Player& player, const LeveEntry& slot )
    {
      using namespace Network::Packets;
      auto packet = makeZonePacket< WorldPackets::Server::FFXIVIpcGuildleve >( player.getId() );
      packet->data() = {};
      packet->data().slot = static_cast< uint8_t >( &slot - player.getLeveJournal().slots.data() );
      packet->data().entry = slot.wire();
      Common::Service< WorldServer >::ref().queueForPlayer( player.getCharacterId(), packet );
    }

    void sendHistory( Entity::Player& player )
    {
      using namespace Network::Packets;
      auto flags = makeZonePacket< WorldPackets::Server::FFXIVIpcLeveCompleteFlags >( player.getId() );
      flags->data().completed = player.getLeveJournal().completed;
      Common::Service< WorldServer >::ref().queueForPlayer( player.getCharacterId(), flags );
    }

    const Trial* definition( uint32_t id )
    {
      for( const auto& trial : trials() )
        if( trial.id == id )
          return &trial;
      return nullptr;
    }

    bool eligible( Entity::Player& player, const Trial& trial )
    {
      if( !trial.sequence )
        return player.isQuestCompleted( trial.quest );
      auto quest = player.getQuest( trial.quest );
      return quest && quest->getSeq() == trial.sequence;
    }

    bool chargeAllowance( Entity::Player& player, const Trial& trial )
    {
      auto& journal = player.getLeveJournal();
      journal.refresh( Common::Util::getTimeSeconds() );
      if( trial.sequence && trial.id != BentbranchTrial )
        return true;
      if( !journal.allowances )
      {
        reply( player, "No leve allowances remain." );
        return false;
      }
      --journal.allowances;
      return true;
    }

    LeveEntry* accept( Entity::Player& player, const Trial& trial, bool restoring = false )
    {
      auto& journal = player.getLeveJournal();
      if( auto slot = journal.find( trial.id ) )
        return slot;
      auto slot = journal.find( 0 );
      if( !slot )
      {
        reply( player, "Your levequest journal is full." );
        return nullptr;
      }
      if( !restoring && !chargeAllowance( player, trial ) )
        return nullptr;
      *slot = {};
      slot->id = static_cast< uint16_t >( trial.id );
      slot->sequence = LeveEntry::Accepted;
      slot->seed = static_cast< uint16_t >( Common::Util::getTimeSeconds() );
      return slot;
    }

    // Trial leves belong to their parent quest. Restore them for characters
    // whose quest predates the journal, including saves awaiting turn-in.
    bool reconcile( Entity::Player& player, const Trial& trial )
    {
      auto& journal = player.getLeveJournal();
      auto slot = journal.find( trial.id );
      const auto quest = player.getQuest( trial.quest );
      if( !quest || ( quest->getSeq() != trial.sequence && quest->getSeq() != 255 ) )
      {
        if( !slot )
          return false;
        *slot = {};
        return true;
      }
      // These regional quest rows do not carry the levemete map unlock.
      player.setRewardFlag( LevequestUnlock );
      if( trial.id == BentbranchTrial && journal.hasCompleted( trial.id ) )
        return false;
      const bool created = !slot;
      if( !slot )
        slot = accept( player, trial, true );
      // Reconnecting to an existing trial must not spend another allowance.
      if( slot && slot->sequence == LeveEntry::Failed && quest->getSeq() == trial.sequence )
      {
        slot->sequence = LeveEntry::Accepted;
        return true;
      }
      if( slot && quest->getSeq() == 255 && slot->sequence != LeveEntry::Complete )
      {
        slot->sequence = LeveEntry::Complete;
        slot->clearClass = static_cast< uint8_t >( player.getClass() );
        return true;
      }
      return created && slot;
    }

    void progress( Entity::Player& player, const Trial& trial, unsigned count )
    {
      reply( player, trial.name + " (" + std::to_string( count ) + "/" + std::to_string( trial.count ) + ")" );
    }

    // The Guide sheet reserves entry zero for the friendly target. The
    // remaining entries are indexed by checkpoint, including empty waves.
    bool prepareGuide( Entity::Player& player, Attempt& attempt, Sapphire::Territory& zone )
    {
      const auto& trial = *attempt.trial;
      auto& guide = attempt.guide;
      auto& exd = Common::Service< Data::ExdData >::ref();
      auto leve = exd.getRow< Excel::Leve >( trial.id );
      if( !leve || trial.route.size() < 3 || trial.route.size() > 9 )
        return false;
      auto battle = exd.getRow< Excel::BattleLeve >( leve->data().GameData );
      if( !battle || battle->data().Rule != 9 )
        return false;
      for( auto id : trial.route )
      {
        auto row = exd.getRow< Excel::Level >( id );
        if( !row || row->data().TerritoryType != trial.territory )
          return false;
        const auto& point = row->data();
        guide.points.push_back( { point.TransX, point.TransY, point.TransZ } );
      }
      guide.waves.resize( guide.points.size() );
      const auto& entries = battle->data().Entry;
      for( size_t i = 1; i < std::size( entries ); ++i )
      {
        const auto& e = entries[ i ];
        if( !e.NameId || !e.BaseId )
          continue;
        for( size_t step = 1; step + 1 < guide.points.size(); ++step )
          guide.waves[ step ].insert( guide.waves[ step ].end(), e.NumOfAppearance[ step ],
            Target{ static_cast< uint32_t >( e.BaseId ), e.NameId, static_cast< uint8_t >( e.Level ) } );
      }

      Encounter::EncounterBNpc actor{};
      actor.layoutId = trial.layout;
      actor.baseId = entries[ 0 ].BaseId;
      actor.nameId = entries[ 0 ].NameId;
      actor.type = Common::BNpcType::Friendly;
      actor.level = entries[ 0 ].Level + attempt.difficulty;
      auto escort = zone.createEncounterBNpc( actor, trial.route.front(), actor.level, guide.points.front() );
      if( !escort )
        return false;
      escort->setTriggerOwnerId( player.getId() );
      escort->setDirectorId( DirectorId );
      escort->setFlag( Entity::NoRoam | Entity::AutoAttackDisabled | Entity::NoDeaggro );
      guide.actor = escort;
      attempt.staged.push_back( escort );
      if( trial.wantedLayout )
      {
        auto row = exd.getRow< Excel::Level >( trial.wantedLayout );
        if( !row || row->data().TerritoryType != trial.territory )
          return false;
        const auto& location = row->data();
        actor.baseId = 850; // Longarm, the optional bounty in Clearing Steer
        actor.nameId = 1053;
        actor.type = Common::BNpcType::Enemy;
        actor.level = trial.level + attempt.difficulty;
        auto wanted = zone.createEncounterBNpc( actor, trial.wantedLayout, actor.level,
          { location.TransX, location.TransY, location.TransZ } );
        if( !wanted )
          return false;
        wanted->setQuestOwner( player );
        wanted->setDirectorId( DirectorId );
        wanted->setFlag( Entity::NoRoam );
        guide.wanted = wanted;
        attempt.enemies.emplace_back( wanted );
        attempt.staged.push_back( wanted );
      }
      return true;
    }

    bool prepareHunt( Entity::Player& player, Attempt& attempt, Sapphire::Territory& zone )
    {
      auto& trial = *attempt.trial;
      auto difficulty = attempt.difficulty;
      auto quest = player.getQuest( trial.quest );
      if( trial.sequence && quest )
        attempt.defeated = savedKills( *quest, trial );
      Encounter::EncounterBNpc actor{};
      actor.layoutId = trial.layout;
      actor.baseId = trial.base;
      actor.nameId = trial.enemy;
      actor.type = Common::BNpcType::Enemy;
      for( uint8_t i = 0; i < trial.count; ++i )
      {
        if( trial.sequence && quest && quest->getBitFlag16( i + 1 ) )
        {
          attempt.enemies.emplace_back();
          continue;
        }
        if( !trial.targets.empty() )
        {
          const auto& target = trial.targets[ i ];
          actor.baseId = target.base;
          actor.nameId = target.name;
          actor.level = target.level + difficulty;
        }

        auto point = trial.center;
        point.x += ( i % 3 - 1 ) * 2.f;
        point.z += 3.f + ( i / 3 ) * 2.f;
        if( trial.id == BentbranchTrial )
        {
          const Common::Vector3 offsets[] = { { -8.f, 0.f, 4.f }, { 1.f, 0.f, -6.f }, { 7.f, 0.f, 6.f } };
          if( auto nav = zone.getNaviProvider(); nav && i < std::size( offsets ) )
          {
            const auto candidate = trial.center + offsets[ i ];
            auto pos = nav->findNearestPosition( candidate.x, candidate.y, candidate.z );
            if( Common::Util::distance( candidate, pos ) < 5.f && nav->isPointReachable( pos, trial.center ) )
              point = pos;
          }
        }
        auto pEnemy = zone.createEncounterBNpc( actor, trial.marker, trial.level + difficulty, point );
        if( !pEnemy )
          return false;
        pEnemy->setQuestOwner( player );
        pEnemy->setDirectorId( attempt.director.getDirectorId() );
        if( trial.id == BentbranchTrial )
          pEnemy->setFlag( Entity::NoRoam );
        attempt.staged.push_back( pEnemy );
        attempt.enemies.emplace_back( pEnemy );
      }
      return !attempt.staged.empty();
    }

    bool start( Entity::Player& player, const Trial& trial, LeveEntry& slot, uint64_t tick, uint8_t difficulty )
    {
      auto zone = Common::Service< Manager::TerritoryMgr >::ref().getTerritoryByGuId( player.getTerritoryId() );
      if( !zone || player.getDirectorId() || attempts.count( player.getId() ) )
        return false;
      Attempt attempt( trial, tick, zone, difficulty );
      attempt.startingClass = static_cast< uint8_t >( player.getClass() );
      if( trial.route.empty() ? !prepareHunt( player, attempt, *zone ) : !prepareGuide( player, attempt, *zone ) )
        return false;

      // Validate and hold the spawns until the client acknowledges DirectorInit.
      auto& active = attempts.emplace( player.getId(), std::move( attempt ) ).first->second;
      player.setDirectorId( DirectorId );
      player.setDirectorInitialized( false );
      sendActorControlSelf( player, player.getId(), DirectorInit, DirectorId, trial.id );
      slot.sequence = LeveEntry::Active;
      slot.clearClass = active.startingClass;
      slot.flags = 0;
      sendSlot( player, slot );
      if( player.getLevel() > trial.level + difficulty + 1 )
        logMessage( player, 1377 );
      if( difficulty )
      {
        slot.flags = difficulty;
        sendSlot( player, slot );
      }
      if( active.defeated && !trial.directions.empty() )
        progress( player, trial, active.defeated );
      return true;
    }

    void stop( Entity::Player& player, const Trial& trial, const char* reason, Result result = Retired )
    {
      auto it = attempts.find( player.getId() );
      if( it != attempts.end() )
        Common::Service< Manager::EventMgr >::ref().sendNotice( player, it->second.director.getDirectorId(), GameResult, { result } );
      leave( player );
      reply( player, reason );
      if( trial.sequence && trial.route.empty() && !trial.directions.empty() &&
          Common::Util::distance( player.getPos(), trial.center ) <= StartRadius )
      {
        reply( player, "Progress saved. Choose Initiate in Journal > Levequests to retry." );
      }
    }
  }// namespace

  bool syncDirector( Entity::Player& player )
  {
    auto it = attempts.find( player.getId() );
    if( it == attempts.end() || player.getDirectorId() != it->second.director.getDirectorId() )
      return false;
    auto& attempt = it->second;
    const auto zone = attempt.zone.lock();
    if( !zone || zone->getGuId() != player.getTerritoryId() || !player.isAlive() )
    {
      leave( player );
      return true;
    }
    // A delayed ready packet can race the update tick. Do not release staged
    // actors after the initialization deadline or restart an expired timer.
    if( !attempt.complete )
    {
      const auto now = Common::Util::getTimeMs();
      if( now >= attempt.expires )
      {
        stop( player, *attempt.trial, "Time is up. The leve has ended.", FailedTimer );
        return true;
      }
      if( !player.isDirectorInitialized() && now >= attempt.readyDeadline )
      {
        stop( player, *attempt.trial, "The leve could not be initialized." );
        return true;
      }
    }
    sync( player, attempt );
    return true;
  }

  void sendJournal( Entity::Player& player )
  {
    if( !Common::isOfflineSession() )
      return;
    auto& journal = player.getLeveJournal();
    for( const auto& trial : trials() )
    {
      if( !trial.sequence )
        continue;
      reconcile( player, trial );
      if( player.isQuestCompleted( trial.quest ) )
      {
        player.setRewardFlag( LevequestUnlock );
        journal.markComplete( trial.id );
      }
    }
    if( journal.lastRefresh || std::any_of( trials().begin(), trials().end(), [ & ]( const Trial& trial ) {
          return player.isQuestCompleted( trial.quest );
        } ) )
      journal.refresh( Common::Util::getTimeSeconds() );
    using namespace Network::Packets;
    auto list = makeZonePacket< WorldPackets::Server::FFXIVIpcGuildleves >( player.getId() );
    for( size_t i = 0; i < journal.slots.size(); ++i )
      list->data().slots[ i ] = journal.slots[ i ].wire();
    Common::Service< WorldServer >::ref().queueForPlayer( player.getCharacterId(), list );
    sendHistory( player );
    sendBalance( player );
  }

  void onQuestChanged( Entity::Player& player, uint16_t questId, bool finished )
  {
    if( !Common::isOfflineSession() )
      return;
    for( const auto& trial : trials() )
    {
      if( !trial.sequence || static_cast< uint16_t >( trial.quest ) != questId )
        continue;
      auto& journal = player.getLeveJournal();
      if( finished )
      {
        player.setRewardFlag( LevequestUnlock );
        journal.markComplete( trial.id );
        journal.refresh( Common::Util::getTimeSeconds() );
      }
      // Keep the address of the original journal slot even when it is cleared.
      auto slot = journal.find( trial.id );
      if( reconcile( player, trial ) )
      {
        if( !slot )
          slot = journal.find( trial.id );
        if( slot )
          sendSlot( player, *slot );
      }
      if( finished )
      {
        sendHistory( player );
        sendBalance( player );
      }
      return;
    }
  }

  bool initiate( Entity::Player& player, const Trial& trial, uint32_t difficulty, uint64_t tick )
  {
    auto& journal = player.getLeveJournal();
    auto slot = journal.find( trial.id );
    if( !slot || slot->sequence != LeveEntry::Accepted || attempts.count( player.getId() ) ||
        !eligible( player, trial ) || difficulty > 4 )
      return false;
    if( !canStart( player, trial ) )
    {
      reply( player, "Use a combat class of level " + std::to_string( trial.level ) + " or higher outside combat." );
      return false;
    }
    if( player.getTerritoryTypeId() != trial.territory )
    {
      reply( player, "Travel to the levequest area before initiating." );
      return false;
    }
    if( Common::Util::distance( player.getPos(), trial.center ) > 40.f )
    {
      const auto delta = trial.center - player.getPos();
      reply( player, "Travel " + std::to_string( static_cast< int >( std::abs( delta.x ) ) ) +
        ( delta.x > 0 ? " yalms east, " : " yalms west, " ) +
        std::to_string( static_cast< int >( std::abs( delta.z ) ) ) + ( delta.z > 0 ? " south." : " north." ) );
      return false;
    }
    if( !start( player, trial, *slot, tick, static_cast< uint8_t >( difficulty ) ) )
    {
      reply( player, "Unable to start this leve. It remains in your journal." );
      return false;
    }
    if( !trial.route.empty() )
      reply( player, "Target your charge and use /beckon within 20 yalms. Lead it to the destination and defend it." );
    else if( !trial.sequence )
      reply( player, trial.name + " started. Defeat " + std::to_string( trial.count ) + " targets." );
    return true;
  }

  void handleJournal( Entity::Player& player, uint32_t command, uint32_t id, uint32_t difficulty )
  {
    if( !Common::isOfflineSession() || !player.isLoadingComplete() )
      return;
    auto& journal = player.getLeveJournal();
    auto trial = definition( id );
    auto slot = trial ? journal.find( trial->id ) : nullptr;
    if( !slot || slot->sequence == LeveEntry::Complete || !eligible( player, *trial ) )
      return;

    const auto it = attempts.find( player.getId() );
    const bool running = it != attempts.end() && it->second.trial == trial;
    switch( command )
    {
      case START_GUILDLEVE:
        initiate( player, *trial, difficulty, Common::Util::getTimeMs() );
        return;
      case RETIRE_GUILDLEVE:
        if( running )
          stop( player, *trial, "Leve stopped." );
        return;
      case CANCEL_GUILDLEVE:
        if( running )
          leave( player );
        *slot = {};
        if( trial->id == BentbranchTrial )
        {
          auto quest = player.getQuest( trial->quest );
          quest->setSeq( 1 );
          for( uint8_t i = 1; i <= trial->count; ++i )
            quest->setBitFlag16( i, false );
          player.updateQuest( *quest );
          reply( player, "Trial withdrawn. Speak with Tierney to accept it again." );
        }
        else if( trial->sequence )
          reply( player, "Trial withdrawn. Use !leve accept " + std::to_string( id ) + " to resume." );
        break;
      case RETRY_GUILDLEVE:
        if( slot->sequence != LeveEntry::Failed || it != attempts.end() )
          return;
        if( !chargeAllowance( player, *trial ) )
          return;
        slot->sequence = LeveEntry::Accepted;
        break;
      case CHANGE_GUILDLEVE_DIFFICULTY:
      {
        if( !running || difficulty >= it->second.difficulty || slot->sequence != LeveEntry::Active )
          return;
        auto& attempt = it->second;
        auto delta = attempt.difficulty - difficulty;
        attempt.difficulty = static_cast< uint8_t >( difficulty );
        slot->flags = ( slot->flags & ~7u ) | difficulty;
        auto lower = [ & ]( const Entity::BNpcPtr& enemy )
        {
          if( !enemy || !enemy->isAlive() || enemy->getLevel() <= delta )
            return;
          enemy->lowerLeveLevel( static_cast< uint8_t >( enemy->getLevel() - delta ) );
          if( player.hasSpawnedActor( enemy->getId() ) )
          {
            enemy->despawn( player.getAsPlayer() );
            enemy->spawn( player.getAsPlayer() );
          }
        };
        lower( attempt.guide.actor.lock() );
        for( auto& weak : attempt.enemies )
          lower( weak.lock() );
        if( player.isDirectorInitialized() )
        {
          sendActorControlSelf( player, player.getId(), SetLeveDifficulty, difficulty );
        }
        updateObjectives( player, attempt );
        break;
      }
      default:
        return;
    }
    if( command == RETRY_GUILDLEVE )
      sendBalance( player );
    sendSlot( player, *slot );
  }

  bool showTrialGuide( Entity::Player& player )
  {
    for( const auto& trial : trials() )
    {
      if( !trial.sequence || trial.directions.empty() || player.getTerritoryTypeId() != trial.territory )
        continue;
      auto quest = player.getQuest( trial.quest );
      if( !quest )
        continue;
      if( quest->getSeq() == trial.sequence )
      {
        // Refresh the journal on a reminder even for an already accepted trial.
        reconcile( player, trial );
        if( auto slot = player.getLeveJournal().find( trial.id ) )
          sendSlot( player, *slot );
        else
          return true; // accept() already reported that the journal is full.
        // In the 3.3 journal UI8AL is a completion flag. Older saves used it
        // as a kill count. The individual target bits preserve those kills.
        const auto count = savedKills( *quest, trial );
        if( trial.id == BentbranchTrial && quest->getUI8AL() )
        {
          quest->setUI8AL( 0 );
          player.updateQuest( *quest );
        }
        reply( player, trial.name + " - " + trial.directions );
        if( count )
          progress( player, trial, count );
        return true;
      }
      if( quest->getSeq() == 255 && !trial.turnIn.empty() )
      {
        reply( player, trial.turnIn );
        return true;
      }
    }
    return false;
  }

  namespace
  {
    bool atTierney( Entity::Player& player )
    {
      auto npc = Common::Service< Data::ExdData >::ref().getRow< Excel::Level >( TierneyActor );
      if( !npc || player.getTerritoryTypeId() != npc->data().TerritoryType )
        return false;
      const auto& row = npc->data();
      return Common::Util::distance( player.getPos(), { row.TransX, row.TransY, row.TransZ } ) <= 10.f;
    }

    // Keep the quest event alive while GuildleveAssignment owns the UI.
    // EventMgr retires the nested handler before resuming the parent scene.
    Event::EventHandlerPtr tierneyScene( Entity::Player& player, uint16_t scene, std::vector< uint32_t > args,
                                         ContinueQuest next )
    {
      auto& events = Common::Service< Manager::EventMgr >::ref();
      auto parent = player.getEvent( BentbranchQuest );
      if( !parent || player.getEvent( TierneyAssignment ) || !atTierney( player ) )
        return nullptr;
      events.eventStart( player, parent->getActorId(), TierneyAssignment, Event::EventHandler::Nest, 0, 0,
        [ parent, next, scene ]( Entity::Player& player, uint64_t )
        {
          if( player.getEvent( BentbranchQuest ) != parent )
            return;
          auto quest = player.getQuest( BentbranchQuest );
          auto& journal = player.getLeveJournal();
          if( quest && ( scene == 3 ? quest->getSeq() == 2 && journal.find( BentbranchTrial ) :
                                    quest->getSeq() == 255 && journal.hasCompleted( BentbranchTrial ) ) )
            next( player );
          Common::Service< Manager::EventMgr >::ref().checkEvent( player, BentbranchQuest );
        } );
      events.playScene( player, TierneyAssignment, scene, HIDE_HOTBAR, std::move( args ) );
      return player.getEvent( TierneyAssignment );
    }
  }

  void offerBentbranch( Entity::Player& player, ContinueQuest next )
  {
    auto& journal = player.getLeveJournal();
    journal.refresh( Common::Util::getTimeSeconds() );
    sendBalance( player );
    auto menu = tierneyScene( player, 3, {}, std::move( next ) );
    if( !menu )
      return;
    menu->setSceneYieldCallback(
      [ seed = static_cast< uint16_t >( Common::Util::getTimeSeconds() ), offered = false ]
      ( Entity::Player& player, uint8_t request, const std::vector< uint32_t >& args ) mutable -> std::vector< uint32_t >
      {
        auto quest = player.getQuest( BentbranchQuest );
        auto trial = definition( BentbranchTrial );
        const bool valid = trial && quest && quest->getSeq() == 1 && atTierney( player ) &&
                           !player.getLeveJournal().find( BentbranchTrial );
        if( request == 0 )
        {
          offered = valid && args.size() == 1 && args.front() == 0;
          if( offered )
            return { 1u << 7, seed, BentbranchTrial << 16 };
          return { 0, 0 };
        }
        if( request != 1 || args.size() != 1 )
          return {};
        if( !offered || !valid || args.front() != BentbranchTrial || !canRegister( player, *trial ) )
          return { args.front(), 0 };
        auto slot = accept( player, *trial );
        if( !slot )
          return { BentbranchTrial, 0 };
        offered = false;
        slot->seed = seed;
        quest->setSeq( 2 );
        player.updateQuest( *quest );
        sendBalance( player );
        sendSlot( player, *slot );
        return { BentbranchTrial, 1 };
      } );
  }

  void redeemBentbranch( Entity::Player& player, ContinueQuest next )
  {
    auto& journal = player.getLeveJournal();
    if( journal.hasCompleted( BentbranchTrial ) )
    {
      next( player );
      return;
    }
    auto trial = definition( BentbranchTrial );
    auto slot = journal.find( BentbranchTrial );
    if( !trial || !slot || slot->sequence != LeveEntry::Complete || !atTierney( player ) )
      return;
    auto menu = tierneyScene( player, 5, { BentbranchTrial }, std::move( next ) );
    if( !menu )
      return;
    // Scene 5 calls LeveCompleted only after the player selects Complete.
    // A normal scene return also occurs on Decline and must never grant loot.
    menu->setSceneYieldCallback(
      [ trial ]( Entity::Player& player, uint8_t request, const std::vector< uint32_t >& args ) -> std::vector< uint32_t >
      {
        auto& journal = player.getLeveJournal();
        auto slot = journal.find( BentbranchTrial );
        auto quest = player.getQuest( BentbranchQuest );
        if( request != 2 || args.size() != 1 || args[ 0 ] != BentbranchTrial || !atTierney( player ) ||
            !quest || quest->getSeq() != 255 || !slot || slot->sequence != LeveEntry::Complete ||
            journal.hasCompleted( BentbranchTrial ) )
          return { BentbranchTrial, 0 };

        const auto difficulty = slot->flags & 7u;
        const bool fast = quest->getUI8B() == 1;
        const bool penalty = quest->getUI8C() == 1 || slot->clearClass != static_cast< uint8_t >( player.getClass() );
        const auto& rules = OfflineRules::get();
        // The reference +4, fast, over-level clear pays 342+266 EXP and 122+66 gil.
        const auto base = penalty ? trial->exp / 2 : trial->exp;
        const auto exp = base + ( trial->exp * ( 8 * difficulty + ( fast ? 7 : 0 ) ) ) / 100;
        const auto gil = trial->gil + ( trial->gil * ( 10 * difficulty + ( fast ? 14 : 0 ) ) + 50 ) / 100;
        journal.markComplete( trial->id );
        *slot = {};
        sendSlot( player, *slot );
        sendHistory( player );
        Common::Service< Manager::PlayerMgr >::ref().onGainExp( player, OfflineRules::scale( exp, rules.leveExp ) );
        if( auto payout = OfflineRules::scale( gil, rules.leveGil ) )
          player.addCurrency( Common::CurrencyType::Gil, payout );
        return { BentbranchTrial, 1 };
      } );
  }

  bool openAssignment( Entity::Player& player, uint64_t actorId, uint32_t eventId )
  {
    const auto actor = static_cast< uint32_t >( actorId );
    if( !Common::isOfflineSession() )
      return false;
    auto event = player.getEvent( eventId );
    if( !event || event->getActorId() != actorId || event->getEventType() != Event::EventHandler::Talk )
      return false;
    auto& exd = Common::Service< Data::ExdData >::ref();
    auto npc = exd.getRow< Excel::Level >( actor );
    auto assignment = exd.getRow< Excel::GuildleveAssignment >( eventId );
    if( !npc || !assignment || player.getTerritoryTypeId() != npc->data().TerritoryType )
      return false;
    // The handler must be listed on this layout's ENpcBase so the levemete
    // scene never opens from an unrelated actor.
    auto base = exd.getRow< Excel::ENpcBase >( npc->data().BaseId );
    if( !base || std::none_of( std::begin( base->data().EventHandler ), std::end( base->data().EventHandler ),
                              [eventId]( const auto& handler ) { return handler.EventHandler == eventId; } ) )
      return false;

    const Common::Vector3 position{ npc->data().TransX, npc->data().TransY, npc->data().TransZ };
    const auto quest = assignment->data().UnlockQuest;
    if( Common::Util::distance( player.getPos(), position ) > 10.f )
    {
      reply( player, "Move closer to the levemete to browse levequests." );
      return true;
    }
    auto& events = Common::Service< Manager::EventMgr >::ref();
    if( !player.isQuestCompleted( quest ) )
    {
      // The client has distinct dialogue before the levequest unlock and before the local trial.
      if( !showTrialGuide( player ) )
        events.playScene( player, eventId, player.hasReward( LevequestUnlock ) ? 4 : 2, HIDE_HOTBAR );
      return true;
    }
    if( !( ( eventId == TierneyAssignment && actor == TierneyActor ) || ( eventId == CostaAssignment && actor == CostaActor ) ) )
    {
      reply( player, "This levemete's menu is unavailable offline. Use !leve to see available battlecraft leves." );
      return true;
    }
    if( attempts.count( player.getId() ) )
    {
      reply( player, "End your current leve before speaking to the levemete." );
      return true;
    }

    // GuildleveAssignment scene 0 owns the category menu and the list. It
    // yields once per page and again for each Accept, until the player exits.
    // A declined return or a relog leaves a completed entry pending here.
    for( const auto& trial : trials() )
    {
      const auto slot = player.getLeveJournal().find( trial.id );
      if( trial.sequence || trial.assignment != actor || !slot || slot->sequence != LeveEntry::Complete )
        continue;
      events.playScene( player, eventId, 5, HIDE_HOTBAR, { trial.id } );
      event->setSceneYieldCallback(
        [ id = trial.id, position ]( Entity::Player& player, uint8_t request,
          const std::vector< uint32_t >& args ) -> std::vector< uint32_t >
        {
          const auto& trial = *definition( id );
          auto& journal = player.getLeveJournal();
          auto slot = journal.find( id );
          if( request != 2 || args.size() != 1 || args.front() != id || !slot ||
              slot->sequence != LeveEntry::Complete || !player.isQuestCompleted( trial.quest ) ||
              player.getTerritoryTypeId() != trial.territory || attempts.count( player.getId() ) ||
              Common::Util::distance( player.getPos(), position ) > 10.f )
            return { id, 0 };

          journal.markComplete( id );
          *slot = {};
          sendSlot( player, *slot );
          sendHistory( player );
          const auto& rules = OfflineRules::get();
          Common::Service< Manager::PlayerMgr >::ref().onGainExp( player, OfflineRules::scale( trial.exp, rules.leveExp ) );
          if( auto gil = OfflineRules::scale( trial.gil, rules.leveGil ) )
            player.addCurrency( Common::CurrencyType::Gil, gil );
          return { id, 1 };
        } );
      return true;
    }

    events.playScene( player, eventId, 0, HIDE_HOTBAR );
    event->setSceneYieldCallback(
      [ quest, position, territory = player.getTerritoryTypeId(), offered = std::vector< uint32_t >{},
        seed = static_cast< uint16_t >( Common::Util::getTimeSeconds() ) ]
      ( Entity::Player& player, uint8_t request, const std::vector< uint32_t >& args ) mutable -> std::vector< uint32_t >
      {
        auto& journal = player.getLeveJournal();
        const bool present = player.getTerritoryTypeId() == territory &&
          Common::Util::distance( player.getPos(), position ) <= 10.f && player.isQuestCompleted( quest ) &&
          !attempts.count( player.getId() );
        if( request == 0 )
        {
          if( !present || args.size() != 1 )
            return { 0, 0 };
          // The client caches each tab. Empty gathering and crafting pages
          // must not invalidate a previously loaded battlecraft list.
          if( args[ 0 ] != 0 )
          {
            reply( player, "This levemete currently offers battlecraft leves only." );
            if( args[ 0 ] == 0x01000000 || args[ 0 ] == 0x02000000 )
              return { args[ 0 ], 0 };
            return { 0, 0 };
          }
          offered.clear();
          for( const auto& trial : trials() )
            if( !trial.sequence && trial.quest == quest && trial.territory == territory && !journal.find( trial.id ) )
              offered.push_back( trial.id );

          // Count occupies bits 7..15. Each following pair is high ID first.
          std::vector< uint32_t > page( 2 + ( offered.size() + 1 ) / 2 );
          page[ 0 ] = static_cast< uint32_t >( offered.size() ) << 7;
          page[ 1 ] = seed;
          for( size_t i = 0; i < offered.size(); ++i )
            page[ 2 + i / 2 ] |= offered[ i ] << ( i % 2 ? 0 : 16 );
          if( offered.empty() )
            reply( player, "You already have all available battlecraft leves in your journal." );
          return page;
        }
        if( request != 1 || args.size() != 1 )
          return {};

        const auto id = args.front();
        auto choice = std::find( offered.begin(), offered.end(), id );
        auto trial = definition( id );
        if( !present || choice == offered.end() || !trial || journal.find( id ) )
          return { id, 0 };
        if( !canRegister( player, *trial ) )
        {
          reply( player, "Use a combat class of level " + std::to_string( trial->level ) + " or higher outside combat." );
          return { id, 0 };
        }
        auto slot = accept( player, *trial );
        if( !slot )
          return { id, 0 };
        slot->seed = seed;
        offered.erase( choice );
        sendBalance( player );
        sendSlot( player, *slot );
        reply( player, trial->name + " accepted. Choose Initiate in Journal > Levequests in the marked area." );
        return { id, 1 };
      } );
    return true;
  }

  bool handleCommand( Entity::Player& player, const std::string& message )
  {
    if( !Common::isOfflineSession() || message.compare( 0, 5, "!leve" ) )
      return false;
    std::istringstream input( message );
    std::string command;
    std::string option;
    input >> command >> option;
    if( command != "!leve" )
      return false;

    const auto it = attempts.find( player.getId() );
    if( it != attempts.end() )
    {
      if( it->second.complete )
        reply( player, "Leve complete. Return to the levemete." );
      else if( option == "cancel" )
      {
        stop( player, *it->second.trial, "Leve stopped." );
      }
      else
      {
        const auto& trial = *it->second.trial;
        if( trial.route.empty() )
          progress( player, trial, it->second.defeated );
        else
          reply( player, trial.name + " " + std::to_string( it->second.guide.percent ) + "% - Use /beckon within 20 yalms." );
        const auto now = Common::Util::getTimeMs();
        const auto seconds = it->second.expires > now ? ( it->second.expires - now + 999 ) / 1000 : 0;
        reply( player, std::to_string( seconds / 60 ) + " min " + std::to_string( seconds % 60 ) +
                       " sec remaining. Use !leve cancel to withdraw." );
      }
      return true;
    }

    if( option.empty() && showTrialGuide( player ) )
      return true;
    const bool acceptOnly = option == "accept";
    if( acceptOnly )
      input >> option;
    auto& journal = player.getLeveJournal();
    std::string choices;
    for( const auto& trial : trials() )
    {
      if( trial.territory != player.getTerritoryTypeId() || !eligible( player, trial ) )
        continue;
      choices += " " + std::to_string( trial.id ) + " " + trial.name;
      if( option != std::to_string( trial.id ) )
        continue;

      auto slot = journal.find( trial.id );
      if( !slot || ( !acceptOnly && slot->sequence == LeveEntry::Failed ) )
      {
        if( !canStart( player, trial ) )
        {
          reply( player, "Use a combat class of level " + std::to_string( trial.level ) + " or higher outside combat." );
          return true;
        }
        // A request for directions must never spend an allowance.
        if( !acceptOnly && !trial.sequence && Common::Util::distance( player.getPos(), trial.center ) > StartRadius )
        {
          reply( player, "Travel to the marked area or use !leve accept " + option + " to accept now." );
          return true;
        }
        if( !slot )
        {
          slot = accept( player, trial );
          if( !slot )
            return true;
          sendBalance( player );
          sendSlot( player, *slot );
        }
      }
      if( acceptOnly )
        reply( player, "Check the Levequests tab in your journal for " + trial.name + "." );
      else
      {
        if( slot->sequence == LeveEntry::Failed )
          handleJournal( player, RETRY_GUILDLEVE, trial.id, 0 );
        initiate( player, trial, 0, Common::Util::getTimeMs() );
      }
      return true;
    }
    reply( player, choices.empty() ? "No unlocked battle leves here." :
           "Use !leve accept <number> to add a leve to your journal. Each repeatable costs one allowance." + choices );
    return true;
  }

  void leave( Entity::Player& player )
  {
    const auto it = attempts.find( player.getId() );
    if( it == attempts.end() )
      return;

    auto attempt = std::move( it->second );
    attempts.erase( it );
    if( attempt.warping )
      Common::Service< Manager::WarpMgr >::ref().cancelWarp( player );
    // A cancelled attempt may still be waiting for the client's init reply.
    if( player.getDirectorId() == attempt.director.getDirectorId() )
    {
      if( player.isDirectorInitialized() )
      {
        sendActorControl( player.getInRangePlayerIds(), player.getId(), SetContentId, 0 );
        if( !attempt.trial->route.empty() )
        {
          const auto& route = attempt.trial->route;
          const auto marker = attempt.guide.markedDestination ? route.back() : route.front();
          sendActorControlSelf( player, player.getId(), RemoveDirectorMarker, marker );
        }
      }
      attempt.director.sendDirectorClear( player );
      player.setDirectorId( 0 );
      player.setDirectorInitialized( false );
    }
    if( attempt.returnDeadline && player.getEvent( DirectorId ) )
      Common::Service< Manager::EventMgr >::ref().eventFinish( player, DirectorId, 1 );
    auto slot = player.getLeveJournal().find( attempt.trial->id );
    if( slot && slot->sequence == LeveEntry::Active )
    {
      slot->sequence = attempt.trial->sequence ? LeveEntry::Accepted : LeveEntry::Failed;
      slot->flags = 0;
      slot->clearClass = 0;
      sendSlot( player, *slot );
    }
    if( auto pZone = attempt.zone.lock() )
    {
      attempt.enemies.push_back( attempt.guide.actor );
      for( auto& weak : attempt.enemies )
      {
        if( auto pEnemy = weak.lock(); pEnemy && pZone->getBNpcs().count( pEnemy->getId() ) )
        {
          pEnemy->hateListClear();
          pZone->removeActor( pEnemy );
        }
      }
    }
  }

  namespace
  {
    void updatePursuit( Entity::Player& player, Attempt& attempt, Sapphire::Territory& zone, uint64_t now )
    {
      for( size_t i = 0; i < attempt.enemies.size(); ++i )
      {
        auto enemy = attempt.enemies[ i ].lock();
        if( !enemy || !enemy->isAlive() || enemy->hasAction() )
          continue;
        auto target = enemy->hateListGetHighest();
        if( !target || !target->isAlive() )
          continue;
        auto controller = enemy->getController();
        if( !attempt.pursuing && attempt.defeated == 2 && enemy->getHp() * 2 <= enemy->getMaxHp() && controller )
        {
          attempt.pursuing = true;
          updateObjectives( player, attempt );
          if( auto nav = zone.getNaviProvider() )
          {
            const auto& from = enemy->getPos();
            const auto& threat = target->getPos();
            auto angle = std::atan2( from.z - threat.z, from.x - threat.x );
            for( auto turn : { 0.f, 0.8f, -0.8f, 1.57f, -1.57f } )
            {
              auto goal = nav->findNearestPosition( from.x + 14.f * std::cos( angle + turn ), from.y,
                                                    from.z + 14.f * std::sin( angle + turn ) );
              if( Common::Util::distance( goal, attempt.trial->center ) > 30.f ||
                  Common::Util::distance( goal, from ) < 6.f || !nav->isPointReachable( from, goal ) )
                continue;
              controller->pathTo( goal, 1.f, AI::Controller::Controller::PreserveCombat );
              break;
            }
          }
          continue;
        }
        if( controller && controller->getPath().m_active )
          continue;
        auto& next = attempt.nextBreath[ i ];
        if( !next )
          next = now + 1500 + i * 350;
        if( now >= next && Common::Util::distance( enemy->getPos(), target->getPos() ) <= 6.f )
        {
          // Action 318 has the 2.5s, six-yalm frontal Frost Breath omen.
          bool cast = Common::Service< Manager::ActionMgr >::ref().handleTargetedAction( *enemy, 318, target->getId(), 0, 80 );
          next = now + ( cast ? 11000 : 1000 );
        }
      }
    }

    void complete( Entity::Player& player, Attempt& attempt, std::optional< Quest > quest )
    {
      const auto& trial = *attempt.trial;
      auto slot = player.getLeveJournal().find( trial.id );
      if( attempt.complete || !slot || slot->sequence != LeveEntry::Active ||
          ( trial.sequence && ( !quest || quest->getSeq() != trial.sequence ) ) )
        return;
      attempt.complete = true;
      slot->sequence = LeveEntry::Complete;
      sendSlot( player, *slot );
      if( trial.sequence )
      {
        quest->setUI8AL( trial.id == BentbranchTrial ? 1 : trial.count );
        if( trial.id == BentbranchTrial )
        {
          quest->setUI8B( attempt.expires >= Common::Util::getTimeMs() + trial.seconds * 750ULL );
          quest->setUI8C( attempt.changedClass || player.getLevel() > trial.level + attempt.difficulty + 1 );
        }
        quest->setSeq( 255 );
        player.updateQuest( *quest );
      }
      Common::Service< Manager::EventMgr >::ref().sendNotice( player, DirectorId, GameResult, { Success } );
      if( !trial.turnIn.empty() )
        reply( player, trial.turnIn );
    }

    void ambush( Entity::Player& player, Attempt& attempt, Sapphire::Territory& zone, const Entity::BNpcPtr& escort )
    {
      const auto step = attempt.guide.next;
      const auto& wave = attempt.guide.waves[ step ];
      if( wave.empty() )
        return;
      for( size_t i = 0; i < wave.size(); ++i )
      {
        Encounter::EncounterBNpc actor{};
        actor.layoutId = attempt.trial->layout;
        actor.baseId = wave[ i ].base;
        actor.nameId = wave[ i ].name;
        actor.level = wave[ i ].level + attempt.difficulty;
        actor.type = Common::BNpcType::Enemy;
        auto pos = escort->getPos();
        const auto angle = 6.2831853f * i / wave.size();
        pos.x += 5.f * std::cos( angle );
        pos.z += 5.f * std::sin( angle );
        if( auto nav = zone.getNaviProvider() )
        {
          auto nearest = nav->findNearestPosition( pos.x, pos.y, pos.z );
          pos = Common::Util::distance( nearest, pos ) <= 5.f ? nearest : escort->getPos();
        }
        auto enemy = zone.createEncounterBNpc( actor, attempt.trial->route[ step ], actor.level, pos );
        if( !enemy )
          continue;
        enemy->setQuestOwner( player );
        enemy->setDirectorId( DirectorId );
        zone.pushActor( enemy );
        attempt.enemies.emplace_back( enemy );
        enemy->hateListAdd( escort, 1 );
      }
      const auto count = static_cast< uint32_t >( wave.size() );
      logMessage( player, 1369, { wave.back().name, count, count - 1 } );
    }

    void updateGuide( Entity::Player& player, Attempt& attempt, Sapphire::Territory& zone, uint64_t tick )
    {
      auto& guide = attempt.guide;
      auto escort = guide.actor.lock();
      if( !escort || !escort->isAlive() )
      {
        stop( player, *attempt.trial, "Your charge has fallen." );
        return;
      }
      if( guide.arrived )
      {
        if( tick >= guide.arrived + 5000 )
          complete( player, attempt, player.getQuest( attempt.trial->quest ) );
        return;
      }
      const auto& pos = escort->getPos();
      const auto separation = Common::Util::distance( player.getPos(), pos );
      if( separation > 75.f )
      {
        stop( player, *attempt.trial, "You strayed too far from your charge." );
        return;
      }
      if( !guide.started && separation <= 20.f )
      {
        guide.started = true;
        updateObjectives( player, attempt );
      }
      if( !guide.markedDestination )
        return;
      if( auto controller = escort->getController(); controller && guide.moveDeadline &&
          ( !controller->getPath().m_active || tick >= guide.moveDeadline ) )
      {
        controller->getPath().m_active = false;
        guide.moveDeadline = 0;
        escort->setFlag( Entity::NoRoam );
      }

      // Progress follows the charge, never the player. A path around a
      // checkpoint can cross its distance threshold without hitting its center.
      const auto& goal = guide.points.back();
      const auto left = Common::Util::distance( pos, goal );
      const auto total = std::max( 1.f, Common::Util::distance( guide.points.front(), goal ) );
      const auto previous = guide.percent;
      const auto step = guide.next;
      guide.percent = static_cast< uint8_t >( std::clamp( 100.f * ( 1.f - left / total ), float( previous ), 99.f ) );
      while( guide.next + 1 < guide.points.size() )
      {
        const auto& point = guide.points[ guide.next ];
        if( left > Common::Util::distance( point, goal ) && Common::Util::distance( pos, point ) > 6.f )
          break;
        logMessage( player, 1824, { guide.percent } );
        ambush( player, attempt, zone, escort );
        ++guide.next;
      }
      if( left <= 8.f )
      {
        guide.percent = 100;
        guide.arrived = tick;
        logMessage( player, 1833, { escort->getBNpcNameId() } );
      }
      if( previous != guide.percent || step != guide.next )
        updateObjectives( player, attempt );
    }

    void offerReturn( Entity::Player& player, Attempt& attempt, uint64_t tick )
    {
      if( attempt.returnDeadline )
      {
        if( tick >= attempt.returnDeadline )
          leave( player );
        return;
      }
      if( player.isOccupiedByEvent() )
      {
        leave( player );
        return;
      }
      attempt.returnDeadline = tick + 30000;
      auto& events = Common::Service< Manager::EventMgr >::ref();
      events.eventStart( player, player.getId(), DirectorId, Event::EventHandler::Unknown, 1, 0 );
      events.playScene( player, DirectorId, 2, NO_DEFAULT_CAMERA | HIDE_HOTBAR, { Success },
        []( Entity::Player& player, const Event::SceneResult& result )
        {
          auto it = attempts.find( player.getId() );
          if( it == attempts.end() || !it->second.complete || it->second.warping || result.eventId != DirectorId )
            return;
          auto& attempt = it->second;
          const auto& trial = *attempt.trial;
          auto event = player.getEvent( DirectorId );
          auto slot = player.getLeveJournal().find( trial.id );
          auto npc = Common::Service< Data::ExdData >::ref().getRow< Excel::Level >( trial.assignment );
          if( result.errorCode != Common::EVENT_SCENE_SUCCESS || result.numOfResults != 1 || result.getResult( 0 ) != 1 ||
              !event || !player.isAlive() || player.isInCombat() || player.getTerritoryTypeId() != trial.territory ||
              !slot || slot->sequence != LeveEntry::Complete || !npc || npc->data().TerritoryType != trial.territory )
          {
            leave( player );
            return;
          }
          const auto& row = npc->data();
          Common::Vector3 destination{ row.TransX, row.TransY, row.TransZ + 2.f };
          if( trial.assignment == 3999029 )
            destination = { 453.79248f, 17.68826f, 470.4469f };
          else if( trial.assignment == TierneyActor )
            destination = { 55.005f, -6.f, 42.809f };
          event->setSceneState( Event::EventHandler::SceneState::WaitingForWarp );
          attempt.warping = true;
          attempt.returnDeadline = Common::Util::getTimeMs() + 30000;
          Common::Service< Manager::WarpMgr >::ref().requestWarp( player, Common::WARP_TYPE_NORMAL_POS,
            destination, std::atan2( row.TransX - destination.x, row.TransZ - destination.z ) );
        } );
      attempt.director.setDirectorSequence( 254 );
      attempt.director.sendDirectorVars( player );
    }
  }

  void finishReturn( Entity::Player& player )
  {
    auto it = attempts.find( player.getId() );
    if( it != attempts.end() && it->second.warping )
    {
      it->second.warping = false;
      leave( player );
    }
  }

  bool onTalk( Entity::Player& player, uint64_t target )
  {
    auto it = attempts.find( player.getId() );
    if( it == attempts.end() || it->second.complete || player.getDirectorId() != DirectorId ||
        !player.isDirectorInitialized() )
      return false;
    auto escort = it->second.guide.actor.lock();
    if( !escort || !escort->isAlive() || target != escort->getId() || escort->getTriggerOwnerId() != player.getId() ||
        escort->getTerritoryId() != player.getTerritoryId() || Common::Util::distance( player.getPos(), escort->getPos() ) > 10.f )
      return false;
    reply( player, "Use /beckon within 20 yalms to lead your charge to the destination." );
    return true;
  }

  bool onEmote( Entity::Player& player, uint64_t target, uint32_t emote )
  {
    auto it = attempts.find( player.getId() );
    if( it == attempts.end() || it->second.complete || emote != 8 || player.getDirectorId() != DirectorId ||
        !player.isDirectorInitialized() || !player.isAlive() || Common::Util::getTimeMs() >= it->second.expires )
      return false;
    auto& attempt = it->second;
    auto& guide = attempt.guide;
    auto escort = guide.actor.lock();
    auto zone = attempt.zone.lock();
    if( !escort || !zone || guide.arrived || !escort->isAlive() || target != escort->getId() ||
        player.getTerritoryId() != zone->getGuId() || escort->getTriggerOwnerId() != player.getId() ||
        Common::Util::distance( player.getPos(), escort->getPos() ) > 20.f )
      return false;

    auto controller = escort->getController();
    if( !controller )
      return false;
    if( controller->getPath().m_active )
    {
      logMessage( player, 1823, { escort->getBNpcNameId() } );
      return true;
    }
    using Controller = AI::Controller::Controller;
    escort->removeFlag( Entity::NoRoam );
    const bool useNav = zone->getNaviProvider() && escort->getAgentId() != -1;
    controller->pathTo( player.getPos(), 2.f, useNav ? Controller::IgnoreActorCollision : Controller::IgnoreNavmesh );
    guide.moveDeadline = Common::Util::getTimeMs() + 15000;
    if( !guide.markedDestination )
    {
      guide.started = true;
      guide.markedDestination = true;
      sendActorControlSelf( player, player.getId(), RemoveDirectorMarker, attempt.trial->route.front() );
      sendActorControlSelf( player, player.getId(), AddDirectorMarker, attempt.trial->route.back() );
      updateObjectives( player, attempt );
    }
    logMessage( player, 1821, { escort->getBNpcNameId(), player.getId() } );
    return true;
  }

  void update( Entity::Player& player, uint64_t tick )
  {
    auto& journal = player.getLeveJournal();
    if( journal.lastRefresh && journal.refresh( Common::Util::getTimeSeconds() ) )
      sendBalance( player );
    const auto it = attempts.find( player.getId() );
    if( it == attempts.end() )
      return;
    auto& attempt = it->second;
    auto zone = attempt.zone.lock();
    const auto& trial = *attempt.trial;
    if( !zone || zone->getGuId() != player.getTerritoryId() || !player.isAlive() )
    {
      leave( player );
      return;
    }
    if( attempt.complete )
    {
      offerReturn( player, attempt, tick );
      return;
    }
    if( attempt.startingClass != static_cast< uint8_t >( player.getClass() ) )
      attempt.changedClass = true;
    auto quest = player.getQuest( trial.quest );
    if( trial.sequence && ( !quest || quest->getSeq() != trial.sequence ) )
      leave( player );
    else if( tick >= attempt.expires )
      stop( player, trial, "Time is up. The leve has ended.", FailedTimer );
    else if( !player.isDirectorInitialized() )
    {
      if( tick >= attempt.readyDeadline )
        stop( player, trial, "The leve could not be initialized." );
    }
    else if( !trial.route.empty() )
      updateGuide( player, attempt, *zone, tick );
    else if( Common::Util::distance( player.getPos(), trial.center ) > 60.f )
      stop( player, trial, "You left the leve area." );
    else if( trial.id == BentbranchTrial )
      updatePursuit( player, attempt, *zone, tick );
  }

  void credit( Entity::Player& player, Entity::BNpc& enemy )
  {
    const auto it = attempts.find( player.getId() );
    if( it == attempts.end() || enemy.getTriggerOwnerId() != player.getId() )
      return;
    auto& attempt = it->second;
    const auto& trial = *attempt.trial;
    if( attempt.complete || !player.isDirectorInitialized() || player.getTerritoryId() != enemy.getTerritoryId() ||
        Common::Util::getTimeMs() >= attempt.expires )
      return;
    if( !trial.route.empty() )
    {
      if( attempt.guide.wanted.lock().get() == &enemy )
      {
        attempt.guide.wanted.reset();
        logMessage( player, 1844, { enemy.getBNpcNameId() } );
      }
      return;
    }
    auto quest = trial.sequence ? player.getQuest( trial.quest ) : std::nullopt;
    if( trial.sequence && ( !quest || quest->getSeq() != trial.sequence ) )
      return;
    for( size_t i = 0; i < attempt.enemies.size(); ++i )
    {
      if( attempt.enemies[ i ].lock().get() != &enemy )
        continue;
      if( quest )
      {
        if( quest->getBitFlag16( i + 1 ) )
          return;
        quest->setBitFlag16( i + 1, true );
      }
      else
        attempt.enemies[ i ].reset();
      ++attempt.defeated;
      updateObjectives( player, attempt );
      progress( player, trial, attempt.defeated );
      if( attempt.defeated == trial.count )
        complete( player, attempt, quest );
      else if( quest )
      {
        quest->setUI8AL( trial.id == BentbranchTrial ? 0 : attempt.defeated );
        player.updateQuest( *quest );
      }
      return;
    }
  }
}
