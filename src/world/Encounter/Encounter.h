#pragma once

#include <memory>
#include <optional>
#include <set>
#include <stack>
#include <tuple>

#include <Actor/BNpc.h>
#include "ForwardsEncounter.h"

#include <Logging/Logger.h>

#include <Territory/InstanceContent.h>

#include <nlohmann/json.hpp>

namespace Sapphire::World::Encounter
{
  enum class EncounterStatus
  {
    UNINITIALIZED,
    IDLE,
    ACTIVE,
    FAIL,
    SUCCESS
  };

  enum class EncounterShape
  {
    BOX,
    CYLINDER,
    POLYGON
  };

  enum class EncounterLogMessage : uint32_t
  {
    WillBeSealed = 2012,
    IsSealed = 2013,
    IsNoLongerSealed = 2014
  };

  enum class EncounterEntityRemoveFlag : uint8_t
  {
    None      = 0x00,
    OnFail    = 0x01,
    OnSuccess = 0x02,
  };

  enum class EncounterBNpcCompletionRole : uint8_t
  {
    None,
    Required
  };

  enum class EncounterCompletionCondition : uint8_t
  {
    AllRequiredParticipantsDefeated
  };

  struct EncounterEObj
  {
    std::string name;
    uint32_t baseId;
    uint32_t boundInstanceId;
    uint32_t instanceId;
    uint8_t state;
    Common::Vector3 pos;
    float scale;
    float rotation;
    uint8_t permissionInvisibility;
    uint32_t animation{ 0 };
    bool collisionDefaultEnabled;
    EncounterEntityRemoveFlag entityRemoveFlag;
  };

  struct TimepointDataBNpcSpawner;

  enum class PartyResponse
  {
    None,
    Stack,
    Spread,
    Cover
  };

  struct PartyInstruction
  {
    PartyResponse response{ PartyResponse::None };
    float radius{ 0.f };
  };

  struct CombatProfile
  {
    uint32_t autoAttackId;
    float range;
    uint32_t intervalMs{ 2500 };
    uint32_t roamingHp{ 0 };
  };

  struct EncounterAction
  {
    std::vector< uint32_t > rotation;
    uint32_t baseId{ 0 };
    uint32_t cooldownMs;
    float range;
    uint32_t hpMax;
    bool targetSelf;
    bool randomPlayer{ false };
    bool npcSkill{ false };
    uint32_t afterAction{ 0 };
    std::vector< uint32_t > assistBases;
    std::vector< uint32_t > allyBases;
    bool includePlayer{ false };
    uint32_t allyHpMax{ 100 };
    uint16_t skipStatus{ 0 };
    uint16_t fallbackPotency{ 0 };
    uint32_t hpMin{ 0 };
    bool once{ false };
    bool selfDestruct{ false };
    uint32_t afterWave{ 0 };
    uint32_t untilWave{ 0 };
    uint32_t requiresPart{ 0 };
    uint32_t afterConsume{ 0 };
    float arenaRadius{ 0.f };
    uint32_t takeoffAction{ 0 };
    uint32_t landingAction{ 0 };
    uint32_t prisonLayout{ 0 };
    uint16_t captiveStatus{ 0 };
    PartyInstruction party;
    std::optional< uint32_t > initialDelayMs;
  };

  struct EncounterActionState
  {
    uint64_t due{ 0 };
    uint64_t triggerAt{ 0 };
    Action::ActionPtr triggerCast;
    size_t index{ 0 };
  };

  enum class FateStart
  {
    Immediate,
    Proximity,
    Interaction
  };

  struct FateCollectionDefinition
  {
    static constexpr size_t HistorySize = 3;

    uint32_t item;
    uint32_t object;
    uint32_t graceSeconds;
    uint32_t reuseSeconds{ 0 };
    uint32_t intro;
    uint32_t request;
    uint32_t empty;
    uint32_t extra;
    uint32_t complete;
    std::map< uint32_t, Common::Vector3 > positions;
  };

  struct FateDefinition
  {
    uint16_t id{ 0 };
    uint8_t level{ 0 };
    uint8_t syncLevel{ 0 };
    bool enabled{ true };
    FateStart start{ FateStart::Immediate };
    uint32_t startLayout{ 0 };
    uint32_t introDialogue{ 0 };
    uint32_t activeDialogue{ 0 };
    uint32_t trackHpLayout{ 0 };
    uint32_t escortPathId{ 0 };
    uint32_t goal{ 0 };
    uint32_t duration{ 0 };
    uint32_t cooldown{ 0 };
    uint32_t exp{ 0 };
    uint32_t gil{ 0 };
    uint32_t seals{ 0 };
    std::optional< FateCollectionDefinition > collection;
  };

  struct FateDefeat
  {
    enum class Type
    {
      None,
      Advance,
      GrantItem,
      Fail
    };

    Type type{ Type::None };
    uint32_t amount{ 0 };
  };

  enum class FateHpScaling : uint8_t
  {
    Fixed,
    Group,
    Boss,
    BossAdd
  };

  struct EncounterBNpc
  {
    uint32_t layoutId;
    uint32_t hp;
    Common::BNpcType type;
    uint32_t flags;
    EncounterBNpcCompletionRole completionRole;
    bool remainOnSuccess{ false };
    bool followsBoss{ false };
    bool timelineOnly{ false };
    std::string spawnEvent;
    std::string despawnEvent;
    bool targetInstigator{ false };
    uint32_t baseId{ 0 };
    uint32_t nameId{ 0 };
    uint8_t level{ 0 };
    bool reserveLayout{ false };
    FateDefeat onDefeat;
    bool combatAlly{ false };
    bool priorityTarget{ false };
    uint32_t initialHp{ 0 };
    FateHpScaling hpScaling{ FateHpScaling::Fixed };
    uint32_t scalingBaseHp{ 0 };
  };

  struct EncounterWave {
    std::vector< uint32_t > layouts;
    uint32_t consumeAction{ 0 };
    uint32_t consumeDelayMs{ 0 };
    uint32_t source{ 0 };
    uint32_t hpMax{ 100 };
    std::vector< uint32_t > protectors;
    bool tetherProtectors{ false };
    bool holdSource{ false };
    uint32_t staggerMs{ 0 };
    uint32_t takeoffAction{ 0 };
    uint32_t landingAction{ 0 };
    std::vector< std::string > switches;
    uint32_t deadlineMs{ 0 };
    uint32_t captiveStatus{ 0 };
    bool spawnAtSource{ false };
    bool exposePart{ false };
    bool regeneratePart{ false };
    uint32_t fuseMs{ 0 };
    uint32_t detonationAction{ 0 };
    uint16_t detonationPotency{ 0 };
    float radius{ 0 };
    uint32_t fragmentLayout{ 0 };
    uint32_t fragmentCount{ 0 };
    std::string device;
  };

  struct DutySupport
  {
    uint32_t statusId;
    int32_t damageDealt;
    int32_t damageTaken;
    int32_t missingHpRegen;
  };

  struct EncounterDefinition
  {
    static EncounterDefinition load( const std::string& path );
    static EncounterDefinition parse( const nlohmann::json& data, const std::string& path );

    std::map< uint32_t, Common::Vector3 > spawnPositions;
    std::vector< EncounterWave > waves;
    uint32_t version{ 30 };
    std::string name;
    uint64_t lockoutDelayMs{ 15000 };
    uint32_t retreatBelowPercent{ 0 };
    uint32_t retreatDurationMs{ 0 };
    std::string retreatPhase;
    std::string retreatActor;
    bool ambient{ false };
    FateDefinition fate;
    bool linkParticipants{ false };
    bool useEnemySkills{ false };
    bool preserveDefeated{ false };
    bool instanceOwned{ false };
    uint32_t waveSpawnFlags{ 0 };
    // BNpc name, base and layout. Zero base or layout means any.
    std::map< std::tuple< uint32_t, uint32_t, uint32_t >, CombatProfile > combatProfiles;
    std::map< uint32_t, std::vector< EncounterAction > > actions;
    std::map< Common::Role, DutySupport > dutySupport;
    std::map< std::string, std::string > objectBindings;
    std::map< std::string, std::vector< std::string > > lockoutObjects;
    nlohmann::json lifecycle;
    std::string key;
    std::string timeline;

    // for BOX shape, this would be m_position = min, m_position2 = max
    // for CYLINDER m_position = center, m_position2.x radius, position2.y height
    Common::Vector3 position;
    Common::Vector3 position2;

    std::vector< EncounterBNpc > participants;
    EncounterCompletionCondition completionCondition;

    EncounterShape shape;
    std::string shapeFileName;

    std::vector< EncounterEObj > entrances;
    std::vector< EncounterEObj > exits;
    std::vector< EncounterEObj > onInitEObjList;
    std::vector< EncounterEObj > onSuccessEObjList;

    uint64_t duration{ 0 };// todo: implement this
    uint32_t placeName{ 0 };

    // todo: all FATEs need bgm handling too, currently only instances are handled
    uint16_t bgmOnEnterRange{ 0 };         // todo: (FATE) implement this in onEnterRange, FATEs change bgm for player on entering
    uint16_t bgmOnExitRangeTeri{ 0 };      // todo: (FATE) implement this in onExitRange
    uint16_t bgmOnExitRangeTeriCombat{ 0 };// todo: (FATE) implement this in onExitRange

    uint16_t bgmInCombat{ 0 };// bgm when encounter is active

    uint16_t bgmToRestore{ 0 };      // default teri bgm, set when encounter has failed
    uint16_t bgmToRestoreCombat{ 0 };// default teri combat bgm, set when encounter has failed

    uint16_t bgmOnFinishTeri{ 0 };      // new teri bgm after encounter success
    uint16_t bgmOnFinishTeriCombat{ 0 };// new teri bgm in combat after encounter success // todo: implement this, sastasha uses different combat bgm for trash after first boss

    bool hasLockout{ false };
  };

  class Encounter : public std::enable_shared_from_this< Encounter >
  {
  public:
    struct Point2D
    {
      float x{ 0.f };
      float z{ 0.f };
    };

    struct Polygon
    {
      std::vector< Point2D > points;
      std::vector< std::vector< Point2D > > holes;
      bool contains( const Common::Vector3& pos ) const;
      Common::Vector3 anchor;
      float minY{ 0.f };
      float maxY{ 0.f };
    };

    Encounter( TerritoryPtr pInstance,
               Event::DirectorPtr pDirector,
               EncounterDefinition definition );

    virtual ~Encounter();

    uint32_t getId() const;

    void init();

    void setDefinition( const EncounterDefinition& definition );

    virtual void start();

    virtual void update( uint64_t currTime );

    void reset();

    void removeBNpcs( bool removeBoss = false );

    uint64_t getStartTime() const;

    void setStartTime( uint64_t startTime );

    Entity::EventObjectPtr getAvailableDevice() const;
    std::optional< Common::Vector3 > hullbreakerShelter( unsigned slot ) const;
    std::optional< Common::Vector3 > krakenCrossing( const Common::Vector3& from, const Common::Vector3& to ) const;
    std::optional< Common::Vector3 > waterspoutHazard() const;
    std::optional< Common::Vector3 > tamTaraDestination( uint32_t playerId ) const;
    std::optional< Common::Vector3 > cloudcover() const;
    bool fireBertha( unsigned index, Entity::Player& gunner );
    std::optional< Common::Vector3 > snowcloakGoal( uint32_t playerId ) const;
    bool behindIcicle( const Common::Vector3& pos ) const;
    bool activateDevice( const std::string& name, Entity::Player* player = nullptr );
    EncounterStatus getStatus() const;

    void setStatus( EncounterStatus status );

    void addBNpc( Entity::BNpcPtr pBNpc, bool bind = false );

    void applyCombatProfile( Entity::BNpc& actor ) const;
    bool controlsSkills( const Entity::BNpc& actor ) const;
    Entity::BNpcPtr getBNpc( uint32_t layoutId ) const;
    bool isSpawnedParticipant( const Entity::BNpc& actor ) const;
    bool isPriorityTarget( const Entity::BNpc& actor ) const;
    bool isCaptive( const Entity::Chara& actor ) const;
    float getSafeRadius() const;
    float getPlatformRadius() const { return m_arenaRadius; }
    bool hasPlatform() const { return m_arenaRadius > 0.f || m_landingAt != 0 || m_jump.actor != 0; }
    bool outsidePlatform( const Common::Vector3& pos ) const;
    bool belowPlatform( const Common::Vector3& pos ) const;
    static std::shared_ptr< Encounter > activePlatform( const Entity::Chara& actor );
    bool hasPolygonArena() const { return m_definition.shape == EncounterShape::POLYGON; }
    const Common::Vector3& getArenaCenter() const;
    PartyInstruction getPartyInstruction( const Entity::BNpc& actor, uint32_t actionId ) const;

    Entity::BNpcPtr spawnParticipant( uint32_t layoutId, uint32_t flags = 0, uint32_t mask = 0, uint32_t invincibility = 0,
                                      const Common::Vector3* pPos = nullptr, float rot = 0.f,
                                      std::optional< Entity::CharaPtr > initialTarget = std::nullopt );
    FateDefeat onParticipantDefeated( Entity::BNpc& npc );
    void spawnWave( Entity::BNpcPtr pOwner, const TimepointDataBNpcSpawner& spawner,
                    std::vector< Entity::BNpcPtr >* created = nullptr );
    void engageAdd( Entity::BNpc& add, Entity::CharaPtr target, bool publish = false );
    bool hasLivingSpawn( uint32_t layoutId ) const;
    void notifyEvent( const std::string& event, Entity::CharaPtr pInstigator = nullptr );
    void removeBNpc( uint32_t layoutId );

    void addPlayer( Entity::PlayerPtr pPlayer, bool bind = false );

    void removePlayer( Entity::PlayerPtr pPlayer );

    void removePlayers();

    const std::set< Entity::PlayerPtr >& getPlayers() const;

    const std::set< Entity::PlayerPtr >& getPlayersInside() const;

    const std::set< Entity::GameObjectPtr >& getActorsInside() const;

    TerritoryPtr getTeriPtr();

    Event::DirectorPtr getDirector();

    uint64_t getLockoutTime() const;

    bool isLocked() const;

    virtual void onEnterRange( Entity::GameObjectPtr pActor );

    virtual void onExitRange( Entity::GameObjectPtr pActor );

    virtual void onChangeStatus( EncounterStatus oldStatus, EncounterStatus newStatus );

    virtual void onLockout();

    void setEntranceEObjLocked( bool locked );

    void setExitEObjLocked( bool locked );

    bool isPositionInside( const Common::Vector3& pos ) const;

    //void addEObj( Entity::EventObjectPtr pEObj );
    Entity::EventObjectPtr getEObjByBaseId( uint32_t baseId ) const;
    Entity::EventObjectPtr getEObjByName( const std::string& name ) const;
    void removeEObj( Entity::EventObjectPtr pEObj );
    void removeEObjs();

    bool canBindActors() const;
    void bindActor( Entity::GameObjectPtr pActor );
    void unbindActor( Entity::GameObjectPtr pActor );
    void unbindActors();
    bool isActorBound( Entity::GameObjectPtr pActor ) const;

    bool callMechanic( const std::string& instanceName, const std::string& func, nlohmann::json& args );

    void setPos( const Common::Vector3& pos );
    Common::Vector3 getPos() const;

    // use to hotswap timeline packs while preserving the encounter
    void setTimelinePack( const std::string& path );
    void setTimelinePack( TimelinePackPtr pTimelinePack );

    TimelinePackPtr getTimelinePack();

  protected:
    void runLifecycle( const std::string& event );
    void engageFateDefenders( const Entity::BNpcPtr& enemy ) const;
    size_t m_nextWave{ 0 };
    uint64_t m_odinWarnAt{ 0 };
    uint64_t m_odinNextAt{ 0 };
    std::vector< std::weak_ptr< Entity::Chara > > m_odinTargets;
    std::vector< uint32_t > m_odinMarkerIds;
    void odinMarker( uint32_t targetId, uint32_t icon );
    void clearOdinMarkers();
    uint64_t m_waveDeadline{ 0 };
    uint64_t m_nextConsume{ 0 };
    uint32_t m_consumingLayout{ 0 };
    uint32_t m_consumedName{ 0 };
    Action::ActionPtr m_consumeCast;
    Action::ActionPtr m_pheromones;
    Action::ActionPtr m_amdaporCast;
    struct AshSequence
    {
      uint64_t guillotine{}, charge{};
      Action::ActionPtr guillotineCast, chargeCast;
      unsigned volley{};
    } m_ash;
    struct BrayfloxHardState
    {
      std::vector< Common::Vector3 > pools;
      Action::ActionPtr surge;
      uint64_t start{}, resume{};
      unsigned phase{};
      std::vector< Entity::BNpcPtr > bombs;
    } m_bray;

    struct HalataliHardState
    {
      Action::ActionPtr cast, wall;
      Entity::EventObjectPtr device;
      std::vector< Entity::CharaPtr > bound;
      uint64_t eyeAt{}, roarAt{};
      unsigned orbs{}, roars{}, scepter{};
    } m_halatali;
    void updateHalataliHard( uint64_t now );
    void releaseStandstill();
    struct QarnHard;
    std::shared_ptr< QarnHard > m_qarnHard;
    void updateQarnHard( uint64_t now );
    void resetQarnHard();
    bool qarnPriority( const Entity::BNpc& actor ) const;
    struct SastashaHard;
    std::shared_ptr< SastashaHard > m_sastashaHard;
    void updateSastashaHard( uint64_t now );
    void resetSastashaHard();

    struct Snowcloak;
    std::shared_ptr< Snowcloak > m_snow;
    void updateSnowcloak( uint64_t now );
    void resetSnowcloak();
    struct VigilHard;
    std::shared_ptr< VigilHard > m_vigilHard;
    void updateVigilHard( uint64_t now );
    struct TamTaraHard;
    std::shared_ptr< TamTaraHard > m_crypt;
    void updateTamTaraHard( uint64_t now );
    void resetTamTaraHard();
    struct HullbreakerState
    {
      uint64_t hungryAt{}, thumpAt{}, feedAt{};
      unsigned trees{}, meals{}, thumps{};
      Entity::EventObjectPtr tree;
      uint64_t diveAt{}, breachAt{}, rippleAt{}, spittleAt{}, bubbleAt{}, whirlAt{};
      Common::Vector3 breach{};
      unsigned ripple{}, spit{}, dives{};
      bool submerged{};
      std::map< uint32_t, uint64_t > trapped;
      std::map< uint32_t, uint64_t > crossing;
      std::weak_ptr< Entity::Chara > marked, seized;
      uint64_t stormAt{}, inkAt{}, hurlAt{}, tentacleAt{};
      Common::Vector3 storm{};
      unsigned storms{}, tentacles{};
      bool placed{};
    } m_isle;
    void updateHullbreaker( uint64_t now );
    void updateSjoorm( Entity::BNpc& worm, uint64_t now );
    void updateKraken( uint64_t now );
    void resetHullbreaker();
    bool dropBanana( const std::string& name, Entity::Player& player );

    struct LostCityState
    {
      std::weak_ptr< Entity::Chara > prey, marked;
      Entity::BNpcPtr wamoura;
      Action::ActionPtr cast, groundCast;
      Common::Vector3 groundPos{};
      uint64_t inhaleAt{}, devourAt{}, digestAt{}, dustAt{}, addAt{}, omenAt{}, pulseAt{}, expiresAt{}, gateUntil{};
      unsigned consumed{}, opened{}, stacks{};
      bool airborne{}, revealed{};
    } m_city;
    void updateLostCity( uint64_t now );
    void resetLostCity();
    bool openLostGate( const std::string& name, Entity::Player& player );
    void updateAmdapor();

    struct
    {
      uint64_t decayAt{ 0 };
      unsigned rage{ 0 };
      uint32_t special{ 0 };
      Action::ActionPtr cast;
      Common::Vector3 landing{};
      std::map< uint32_t, std::weak_ptr< Entity::Chara > > grips;
    } m_pharos;
    void updatePharos( uint64_t time );
    void setBroodRage( Entity::BNpcPtr zu, unsigned stacks );
    void releaseSergeants( bool all );
    uint64_t m_reinforcementsAt{ 0 };
    std::weak_ptr< Entity::Chara > m_chorusTarget;
    uint64_t m_chorusAt{ 0 };
    uint64_t m_orbMoveAt{ 0 };
    size_t m_completedWaves{ 0 };
    bool m_partRegenerated{ false };
    float m_arenaRadius{ 0.f };
    float m_pendingRadius{ 0.f };
    uint64_t m_landingAt{ 0 };
    struct Jump
    {
      uint32_t actor{}, flags{};
      uint32_t takeoff{}, landing{}, cast{}, castTime{};
      uint16_t potency{};
      float radius{};
      uint64_t launchAt{}, moveAt{}, touchdownAt{}, resumeAt{};
      bool revealQueued{};
      Common::InvincibilityType invincibility{ Common::InvincibilityNone };
    } m_jump;
    uint32_t m_partFlags{ 0 };
    uint32_t m_prisonLayout{ 0 };
    void restrain( const Entity::CharaPtr& target, const Entity::BNpcPtr& prison, uint16_t status );
    void updateJump( uint64_t time );
    void jump( Entity::BNpc& boss, uint64_t time, uint32_t duration, uint32_t takeoff, uint32_t landing,
               const EncounterAction* collapse = nullptr );
    void updateBoundary( uint64_t time );
    std::weak_ptr< Entity::Chara > m_pCaptive;
    std::weak_ptr< StatusEffect::StatusEffect > m_pRestraint;
    bool m_addedAffliction{ false };
    void releaseCaptive();
    bool m_deviceActive{ false };
    size_t m_nextSwitch{ 0 };
    std::map< uint32_t, uint64_t > m_staggerUntil;
    uint64_t m_detonationTime{ 0 };
    Action::ActionPtr m_detonationCast;
    std::map< uint32_t, Action::ActionPtr > m_selfDestructs;
    Entity::BNpcPtr deviceSource() const;
    void splitInBlast( const Common::Vector3& origin, float radius );
    void updateWaves( uint64_t time );
    bool updateConsumption( const EncounterWave& wave, uint64_t time );
    void updateCuttersCry( uint64_t time );
    void updateAsh( uint64_t time );
    void updateBrayfloxHard( uint64_t time );
    struct Gungnir
    {
      struct Spear
      {
        Entity::BNpcPtr actor;
        uint64_t fieldAt;
        std::map< uint32_t, std::weak_ptr< Entity::Player > > victims;
      };
      Action::ActionPtr cast;
      uint64_t impactAt{};
      uint64_t nextTick{};
      bool triple{};
      std::vector< Common::Vector3 > landings;
      std::vector< Spear > spears;
    };
    Gungnir m_gungnir;
    void armGungnir( Entity::BNpc& odin, uint64_t time );
    void updateGungnir( uint64_t time );
    void clearGungnir();
    void updateActions( uint64_t time );
    void assistParticipants();
    bool loadEncounterShape( const std::string& path );

    void refreshParticipants();
    virtual void handleInRangeActors( const std::set< Entity::GameObjectPtr >& inRange );

    uint32_t m_id{ 0 };
    uint64_t m_startTime{ 0 };
    uint64_t m_duration{ 0 }; // 0 for unlimited duration
    uint64_t m_lastTick{ 0 };
    uint64_t m_lastRangeTick{ 0 };
    uint64_t m_lockoutTime{ 0 };
    uint64_t m_failTime{ 0 };
    uint64_t m_finishTime{ 0 };
    uint64_t m_retreatEnd{ 0 };
    uint64_t m_nextActionUpdate{ 0 };
    uint64_t m_ledgeStart{ 0 };
    std::unordered_map< uint64_t, EncounterActionState > m_actionStates;
    std::map< std::pair< uint32_t, uint32_t >, std::vector< uint32_t > > m_spawnSlots;
    uint32_t m_placeName{ 0 };

    Common::Vector3 m_position;
    Polygon m_hull;
    std::vector< Polygon > m_regions;

    // <name, pEObj >
    std::map< std::string, Entity::EventObjectPtr > m_eobjs;
    std::map< std::string, Entity::EventObjectPtr > m_entranceEObjs;
    std::map< std::string, Entity::EventObjectPtr > m_exitEObjs;
    std::map< std::string, EncounterEObj > m_setupEObjs;

    std::set< Entity::GameObjectPtr > m_actorsInside;
    std::set< Entity::GameObjectPtr > m_boundActors;
    std::set< Entity::PlayerPtr > m_playersInside;
    std::set< Entity::PlayerPtr > m_playerList;
    std::unordered_map< uint32_t, Entity::BNpcPtr > m_bnpcs;
    std::unordered_map< uint32_t, Entity::BNpcPtr > m_bossBnpcs;
    EncounterStatus m_status{ EncounterStatus::IDLE };
    Event::DirectorPtr m_pDirector;
    TerritoryPtr m_pTeri;
    std::shared_ptr< TimelinePack > m_pTimeline;

    EncounterDefinition m_definition;

  };


}
