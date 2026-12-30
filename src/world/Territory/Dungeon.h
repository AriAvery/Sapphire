#pragma once

#include <Common.h>
#include "ForwardsZone.h"
#include <Network/PacketDef/Zone/Loot.h>

#include <array>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace Sapphire::World
{
  class Dungeon
  {
  public:
    explicit Dungeon( InstanceContent& instance );
    void load( const std::string& name );
    bool startCastrumGun( Entity::Player& player, uint32_t entityId );
    bool fireCastrumGun( Entity::Player& player, const Common::Vector3& pos, uint32_t requestId );
    void meetPathfinder( Entity::Player& player );
    void update( uint64_t tickCount );
    bool finalEncounterActive() const;
    bool watchingBossIntro( const Entity::BNpc& actor ) const;
    void interact( Entity::Player& player, Entity::EventObject& object );
    std::string startBossTest( Entity::Player& player, const std::string& choice );
    bool isCurrentObjective( const std::string& name ) const;
    using Coffer = Network::Packets::WorldPackets::Server::FFXIVIpcCreateTreasure;
    std::vector< Coffer > getCoffers( const Entity::Player& player ) const;
    void sendCoffers( Entity::Player& player, uint32_t treasureId = 0 ) const;
    bool openTreasure( Entity::Player& player, uint32_t treasureId );
    void updateLoot( uint64_t tickCount );
    using LootRight = Network::Packets::WorldPackets::Server::FFXIVIpcLootRight;
    std::vector< LootRight > getLootRights( Entity::Player& player ) const;
    void sendLootRights( Entity::Player& player, uint32_t treasureId = 0 ) const;
    std::string selectLoot( Entity::Player& player, uint32_t treasureId, uint32_t slot, uint8_t action );
    std::string vote( Entity::Player& player, const std::string& choice );
    const std::optional< Common::Vector3 >& getCheckpoint() const;
    std::optional< Common::Vector3 > entranceGoal() const;
    const std::optional< Common::Vector3 >& partyDestination() const { return m_partyDestination; }
    void applyDoom( Entity::CharaPtr source, Entity::CharaPtr target );
    void startYggr( Entity::CharaPtr source, Entity::CharaPtr target );
    Entity::EventObjectPtr cleansingFruit( Entity::Player& player ) const;
    Entity::EventObjectPtr nearestLamp( const Common::Vector3& from ) const;
    bool extinguishLamp( Entity::Player& player, Entity::EventObject& lamp );
    struct Pool {
      Entity::AreaObjectPtr actor;
      uint64_t expires;
    };
    const std::deque< Pool >& toxicPools() const { return m_toxicPools; }
    const std::deque< Pool >& icePools() const { return m_icePools; }
    const std::deque< Pool >& firebombs() const { return m_westwind.fires; }
    const Common::Vector3* missileWarning() const { return m_westwind.strikeAt ? &m_westwind.strikePos : nullptr; }
    const std::optional< Common::Vector3 >& sandPillar() const { return m_worm.pillar; }
    const std::optional< Common::Vector3 >& earthbreak() const { return m_worm.breach; }
    void slithyAction( uint32_t action, Entity::CharaPtr caster, Entity::CharaPtr target );
    const auto& standards() const { return m_standards.actors; }
    const auto& standardEffects() const { return m_standards.effects; }
    float wildCardRadius() const { return m_card.radius; }
    const auto& ultimaOrbs() const { return m_ultima.orbs; }
    uint64_t ultimaMoveAt() const { return m_ultima.moveAt; }
    unsigned ultimaWave() const { return m_ultima.wave; }
    bool ultimaDone() const { return m_ultima.done; }

  private:
    struct Castrum {
      uint64_t clock{};
      std::array< uint64_t, 2 > pumpAt{};
      Entity::BNpcPtr cid, wall, generator, craft;
      std::array< Entity::BNpcPtr, 12 > formation{};
      bool batteryStarted{};
      std::set< uint32_t > shipViewers, pendingCrashViewers;
      std::vector< Common::Vector3 > path;
      size_t segment{}, point{};
      uint64_t last{}, nextShot{}, nextCast{}, crash{};
      unsigned shots{}, hits{};
      Common::Vector3 origin{};
    } m_castrum;
    void updateCastrum( uint64_t now );
    void fireCastrumBattery( Entity::Player& player, Entity::EventObject& object );
    struct Artillery {
      uint64_t now{};
      uint32_t armorId{};
      struct Loader {
        uint32_t destination{};
        uint64_t arrival{}, home{};
        Common::Vector3 start{};
      };
      std::map< uint32_t, uint32_t > aims;
      std::array< Loader, 2 > loaders{};
      std::array< bool, 4 > loaded{};
      std::array< uint64_t, 6 > restore{};
    } m_artillery;
    void updateCastrumArtillery( uint64_t now );
    void loadCastrumMissile( Entity::Player& player, size_t side );

    struct Lift {
      struct Landing {
        Entity::EventObjectPtr gate, call, lever;
        Common::Vector3 center;
      };
      Landing floors[ 2 ];
      Entity::EventObjectPtr platform;
      size_t step;
      unsigned floor{ 0 };
      uint64_t arrival{ 0 };
      std::vector< std::weak_ptr< Entity::Player > > riders;
      std::weak_ptr< Entity::Player > boardedAtLanding;
    };
    std::vector< Lift > m_lifts;
    void setLiftControls( Lift& lift );
    bool useLift( Entity::Player& player, Entity::EventObject& object );
    void updateLifts( uint64_t now );

    struct Step {
      std::vector< std::string > encounters;
      std::vector< std::string > objects;
      std::vector< std::string > open;
      std::vector< std::string > optional;
      std::string skipIf;
      std::optional< Common::Vector3 > destination;
      std::optional< Common::Vector3 > checkpoint;
      std::optional< uint8_t > sequence;
    };

    struct Treasure {
      std::string encounter;
      std::string objective;
      std::string table;
      uint32_t directItem{ 0 };
      uint64_t createdAt{ 0 };
      uint32_t layoutId;
      uint32_t baseId;
      Common::Vector3 position;
      float rotation;
      uint32_t id{ 0 };
      bool opened{ false };
      uint64_t removeAt{ 0 };
    };

    void beginStep();
    void finishStep();
    void updateBossIntro( const std::string& key );
    struct ValeFruit
    {
      Entity::EventObjectPtr object;
      uint64_t readyAt = 0;
      uint32_t status = 0;
    };
    struct Germination
    {
      Entity::BNpcPtr fruit;
      Action::ActionPtr cast;
    };
    std::array< ValeFruit, 16 > m_fruit{};
    std::vector< Germination > m_germinating, m_valePods;
    void updateValePods();
    Action::ActionPtr m_sow;
    uint64_t m_sowAt = 0;
    uint32_t m_valeStatus = 0;
    void updateVale( const std::string& key, uint64_t now );
    void eatFruit( Entity::Player& player, Entity::EventObject& object );
    void updateDarkhold( uint64_t now );
    void movePatrolEye( uint64_t now );
    struct Darkhold {
      Entity::BNpcPtr patrol;
      bool warned{ false };
      bool cellHint{ false }, hallHint{ false }, holdHint{ false };
      uint64_t movedAt{ 0 }, pulseAt{ 0 }, changeAt{ 0 };
      unsigned light{ 3 };
    } m_darkhold;
    void initObjectives();
    bool interactObjective( Entity::Player& player, Entity::EventObject& object );
    void updateObjectives( const std::string& key, uint64_t now );
    void updateQarn( const std::string& key, uint64_t now );
    void updateGyges( uint64_t now );
    struct Breach {
      uint32_t bossId{ 0 };
      struct Strike {
        uint64_t due{ 0 };
        uint64_t slam{ 0 };
      };
      unsigned servants{ 0 };
      bool eastBroken{ false };
      bool westBroken{ false };
      uint64_t nextServant{ 0 };
      std::map< uint32_t, Strike > nextStrike;
    } m_breach;
    void updateBattrap( uint64_t now );
    void updateGraffias( uint64_t now );
    void updateVigilAmbushes( uint64_t now );
    void updateGaruda( uint64_t now );
    void updateWestwind( uint64_t now );
    struct Westwind
    {
      enum class Phase { Opening, Shields, Reinforcements, Missiles };
      Phase phase{ Phase::Opening };
      uint32_t bossId{};
      unsigned step{};
      uint64_t due{}, addsAt{}, strikeAt{}, fireAt{}, pulseAt{};
      Common::Vector3 strikePos{}, firePos{};
      std::deque< Pool > fires;
    } m_westwind;
    void ultimaAirships( unsigned wave, uint8_t timeline, Entity::BNpcPtr boss );
    void updateStandards();
    void clearStandards();
    struct Standards
    {
      uint32_t bossId{};
      std::array< unsigned, 4 > effects{ 14, 61, 439, 621 };
      std::array< Entity::BNpcPtr, 4 > actors{};
      std::vector< std::weak_ptr< Entity::Chara > > recipients;
    } m_standards;
    void updateFerdiad( uint64_t now );
    struct WildCard
    {
      uint32_t bossId{};
      uint64_t start{};
      unsigned wave{}, ringSize{};
      float radius{};
      bool frozen{};
      Entity::AreaObjectPtr ring;
    } m_card;
    void updateUltima( uint64_t now );
    struct Ultima
    {
      uint32_t bossId{ 0 };
      bool started{ false }, done{ false };
      uint64_t moveAt{ 0 };
      unsigned wave{ 1 }, pairCount{ 2 };
      uint64_t nextAt{ 0 };
      enum class Phase { Orbs, Approach, Falling, Impact, Recovery } phase{ Phase::Orbs };
      std::array< Entity::BNpcPtr, 8 > orbs;
      std::array< Common::Vector3, 8 > from{}, pos{};
      std::array< bool, 4 > consumed{ false, false, false, false };
    } m_ultima;
    struct HowlingEye {
      enum class Phase { Ground, Depart, Return, Casting, Recover };
      enum class Jump { North, South, Plumes, Blast, Song, Shriek };
      Phase phase{ Phase::Ground };
      Jump jump{ Jump::North };
      uint32_t bossId{ 0 }, addedFlags{ 0 };
      uint64_t due{ 0 }, waveAt{ 0 }, stormAt{ 0 }, moveAt{ 0 };
      Action::ActionPtr cast;
      struct Plume {
        uint32_t actorId, rock;
        uint64_t depart, expires;
        Common::Vector3 destination;
      };
      std::vector< Plume > plumes;
    } m_garuda;
    void updateChudoYudo( uint64_t now );
    void updateKoshchei( uint64_t now );
    struct VigilAmbushes {
      std::set< uint32_t > triggered;
      std::map< uint32_t, uint64_t > departures;
      std::map< std::string, uint64_t > blizzards;
    } m_vigil;
    struct Swinge {
      enum class Phase { Ground, Run, Cast, Recover };
      Phase phase{ Phase::Ground };
      uint32_t bossId{ 0 }, addedFlags{ 0 };
      uint64_t due{ 0 }, movedAt{ 0 };
      unsigned remaining{ 0 };
      Common::Vector3 destination{};
    } m_swinge;
    struct Typhoon {
      uint32_t bossId{ 0 };
      uint64_t movedAt{ 0 }, pulseAt{ 0 }, expires{ 0 };
      Action::ActionPtr cast;
      Common::Vector3 destination{};
    } m_typhoon;
    void updateIsgebind( uint64_t now );
    void updateTioman( uint64_t now );
    struct TiomanFight {
      uint32_t bossId{ 0 }, marked{ 0 };
      uint64_t due{ 0 }, blastAt{ 0 }, cometAt{ 0 }, impactAt{ 0 }, volleyAt{ 0 };
      unsigned step{ 0 }, volley{ 0 }, comet{ 0 };
      bool wings{ false }, finalPhase{ false };
      Common::Vector3 blast{};
      std::vector< uint32_t > meteors;
      Action::ActionPtr cast;
    } m_tioman;
    void updateTunnelWorm( uint64_t now );
    struct WormBurrow {
      enum class Phase { Ground, Charge, Vortex, Pull, Return, Breach, Recovery };
      Phase phase{ Phase::Ground };
      uint32_t bossId{ 0 }, addedFlags{ 0 };
      uint64_t due{ 0 };
      bool vortex{ false };
      unsigned step{ 0 };
      Common::Vector3 direction{};
      std::set< uint32_t > struck;
      std::optional< Common::Vector3 > pillar, breach;
    } m_worm;
    struct IsgebindFlight {
      enum class Phase { Ground, Ice, Approach, Cauterize, Return, Touchdown, Recovery };
      Phase phase{ Phase::Ground };
      uint32_t bossId{ 0 }, addedFlags{ 0 };
      uint64_t due{ 0 };
      unsigned flight{ 0 }, volley{ 0 }, pass{ 0 }, side{ 0 };
      Common::Vector3 landing{};
      std::vector< Action::ActionPtr > sheets;
    } m_isgebind;
    std::deque< Pool > m_icePools;
    void updateAmandine( uint64_t now );
    void updateAiatar( uint64_t now );
    void updateBrayflox( const std::string& key, uint64_t now );
    void updatePathfinders();
    struct Rescue
    {
      Entity::BNpcPtr pathfinder;
      std::vector< Entity::BNpcPtr > attackers;
      bool warned{ false };
    };
    std::map< uint32_t, Rescue > m_rescues;
    uint64_t m_nextWhistle{ 0 };
    uint64_t m_nextBangToss{ 0 };
    uint64_t m_bangTossEnd{ 0 };
    uint8_t m_lampPhase{ 0 };
    std::array< uint64_t, 4 > m_lampDue{};
    std::optional< uint64_t > m_amandineStart;
    uint8_t m_amandineSpawns{ 0 };
    Action::ActionPtr m_vomit;
    std::deque< Pool > m_toxicPools;
    uint64_t m_toxicPulse{ 0 };
    void updateRedbellies( uint64_t now );
    void updateGoblinBombs( const std::string& key, uint64_t now );
    void updateBubbles( uint64_t now );
    void updateBlueFlames();
    void updateCamio( uint64_t now );
    void updateGiants();
    uint64_t m_camioRaise{ 0 };
    std::map< uint32_t, uint64_t > m_bubbleTimers;
    std::set< uint32_t > m_fallenHounds;
    uint32_t m_busoId{ 0 };
    void openGate( const std::string& name );
    void updateDoom( uint64_t now );
    void updateYggr( uint64_t now );
    void resetYggr();
    struct Yggr
    {
      std::weak_ptr< Entity::Chara > caster;
      std::weak_ptr< Entity::Chara > target;
      uint64_t nextPulse{ 0 };
      unsigned hits{ 0 };
      std::array< unsigned, 4 > durability{ 4, 4, 4, 4 };
      bool active{ false };
      bool prepared{ false };
    } m_yggr;
    void unlockTreasure();
    void fadeTreasure( uint32_t treasureId );
    void finishLoot( uint32_t treasureId, uint8_t slot, uint32_t winnerId, uint8_t roll = 0 );
    using LootAction = Network::Packets::WorldPackets::Client::LootAction;
    std::string resolveLoot( Entity::Player& player, uint32_t treasureId, uint32_t slot, std::optional< LootAction > choice );
    bool canRoll( const Entity::Player& player ) const;
    void sendLootResult( uint32_t treasureId, uint8_t slot, uint32_t winnerId, uint8_t roll ) const;

    InstanceContent& m_instance;
    bool m_visibleObjectives{ false };
    bool m_scriptedDirector{ false };
    std::vector< Step > m_steps;
    std::vector< Treasure > m_treasure;
    std::set< std::string > m_used;
    std::map< std::string, uint64_t > m_terminalDeadlines;
    void updateTerminals( uint64_t now );
    std::set< std::string > m_optional;
    std::set< std::string > m_completed;
    std::optional< Common::Vector3 > m_partyDestination;
    Entity::AreaObjectPtr m_poisonPool;
    Action::ActionPtr m_stickyWeb;
    Action::ActionPtr m_deadlyThrust;
    std::vector< Entity::BNpcPtr > m_bossPods;
    uint32_t m_graffiasId{ 0 };
    uint64_t m_nextPool{ 0 };
    uint64_t m_nextChanterCast{ 0 };
    uint64_t m_nextBombVolley{ 0 };
    bool m_largeBombThrown{ false };
    std::vector< std::weak_ptr< Entity::Chara > > m_doomed;
    uint64_t m_doomDeadline{ 0 };
    uint64_t m_nextWespes{ 0 };
    size_t m_tile{ 0 };
    std::optional< Common::Vector3 > m_checkpoint;
    size_t m_step{ 0 };
    struct Drop {
      uint32_t treasureId;
      uint8_t slot;
      uint32_t item;
      uint32_t order;
      uint64_t expiresAt;
      std::weak_ptr< Entity::Player > owner;
      int playerRoll{ 0 };
      int companionRoll{ 0 };
      std::weak_ptr< Entity::Player > winner;
    };
    bool m_bossIntroTriggered{ false };
    std::set< uint32_t > m_bossIntroSent;
    uint64_t m_tickCount{ 0 };
    uint32_t m_nextOrder{ 0 };
    std::deque< Drop > m_drops;
  };
}// namespace Sapphire::World
