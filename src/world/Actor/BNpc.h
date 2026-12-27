#pragma once

#include <Common.h>

#include "Chara.h"
#include "AI/DungeonHazard.h"
#include <ForwardsCommon.h>
#include "ForwardsZone.h"
#include "Npc.h"
#include "SubActor.h"
#include <array>
#include <limits>
#include <map>
#include <queue>
#include <unordered_map>

namespace Sapphire::Entity
{

  struct HateListEntry {
    uint32_t m_hateAmount;
    CharaPtr m_pChara;
  };
  using HateListEntryPtr = std::shared_ptr< HateListEntry >;
  using HateList = std::unordered_map< uint32_t, HateListEntryPtr >;

  enum class BNpcState
  {
    Idle,
    Combat,
    Retreat,
    Roaming,
    JustDied,
    Dead,
  };

  enum BNpcFlag
  {
    Immobile = 0x001,
    TurningDisabled = 0x002,
    Invincible = 0x004,
    StayAlive = 0x008,
    NoDeaggro = 0x010,
    Untargetable = 0x020,
    AutoAttackDisabled = 0x040,
    Invisible = 0x080,
    NoRoam = 0x100,
    DeviceCharge = 0x200,
    PassiveObject = 0x400, // Destructible scenery. Only explicit mechanics may act.
    EncounterAdd = 0x800, // Spawned by a timeline after the initial pack.

    Intermission = 0x77// for transition phases to ensure boss only moves/acts when scripted
  };

  const std::array< uint32_t, 50 > BnpcBaseHp =
          {
                  44, 51, 59, 68, 91,
                  108, 126, 143, 160, 192,
                  217, 243, 268, 293, 319,
                  344, 369, 394, 420, 413,
                  458, 493, 532, 568, 594,
                  641, 677, 714, 750, 780,
                  887, 965, 1055, 1142, 1220,
                  1306, 1409, 1515, 1587, 1601,
                  1703, 1789, 1872, 2008, 2112,
                  2180, 2314, 2383, 2501, 2589 };

  /*!
  \class BNpc
  \brief Base class for all BNpcs

  */
  class BNpc : public Npc
  {

  public:
    BNpc();

    BNpc( uint32_t id, std::shared_ptr< Common::BNpcCacheEntry > pInfo, const Territory& zone );
    BNpc( uint32_t id, std::shared_ptr< Common::BNpcCacheEntry > pInfo, const Territory& zone, uint32_t hp, Common::BNpcType type );

    virtual ~BNpc() override;

    void createSubActors( const std::vector< std::string >& names );
    SubActor* getSubActor( const std::string& name );
    void cancelSubActors();
    const std::vector< SubActor >& getSubActors() const { return m_subActors; }
    void setEncounterHp( uint32_t hp ) { m_hp = m_maxHp = hp; }
    void setChannelingTarget( uint32_t target ) { m_channelingTarget = target; }
    uint32_t getChannelingTarget() const { return m_channelingTarget; }
    void setDisplayFlags( uint32_t flags ) { m_displayFlags = flags; }
    uint32_t getDisplayFlags() const { return m_displayFlags; }
    enum class PartState : uint8_t { Default, Visible, Broken };
    bool attachPart( const BNpc& parent );
    void updatePartPosition( const BNpc& parent, bool broadcastUpdate = true );
    uint32_t getPartParentId() const { return m_partParentId; }
    uint8_t getPartIndex() const { return m_partIndex; }
    const auto& getPartStates() const { return m_partStates; }
    void setPartState( const BNpc& part, PartState state );
    void setModelPartState( uint8_t index, PartState state, uint32_t target = Common::INVALID_GAME_OBJECT_ID );
    size_t getSubActorCount() const { return m_subActors.size(); }

    void init();

    World::AI::Controller::Controller* getController() override;
    bool setController( World::AI::Controller::ControllerUPtr pController );
    void detachController();

    void spawn( PlayerPtr pTarget ) override;
    void despawn( PlayerPtr pTarget ) override;

    uint16_t getModelChara() const;
    uint8_t getLevel() const override;
    void lowerLeveLevel( uint8_t level );

    uint32_t getBNpcBaseId() const;
    uint32_t getBNpcNameId() const;

    uint8_t getEnemyType() const;

    uint64_t getWeaponMain() const;
    uint64_t getWeaponSub() const;

    const BNpcBaseData& getSenseData() const;

    uint8_t getAggressionMode() const;

    uint32_t getTriggerOwnerId() const;
    void setTriggerOwnerId( uint32_t triggerOwnerId );

    float getNaviTargetReachedDistance() const;
    uint64_t getLastNaviMoveRequest() const;
    bool getNaviIsPathing() const;
    void setNaviIsPathing( bool pathing );
    Common::Vector3 getNaviLastMoveTarget() const;
    Common::Vector3 getNaviMoveTarget() const;

    // return true if it reached the position
    bool moveTo( const Common::Vector3& pos, float targetReachedDist = std::numeric_limits< float >::max() );

    bool moveTo( const Entity::Chara& targetChara, float targetReachedDist = std::numeric_limits< float >::max() );

    void sendPositionUpdate( uint64_t tickCount );
    void warpTo( const Common::Vector3& destination );
    bool isFacingLocked() const;
    void finishDirectionalCast( uint32_t actionId );

    BNpcState getState() const;
    void setState( BNpcState state );

    float getCurrentSpeed() const;

    const HateList& getHateList() const;
    void hateListClear();
    uint32_t hateListGetValue( const Sapphire::Entity::CharaPtr& pChara );
    uint32_t hateListGetHighestValue();
    CharaPtr hateListGetHighest();
    void hateListAdd( const CharaPtr& pChara, int32_t hateAmount );
    void hateListAddDelayed( const CharaPtr& pChara, int32_t hateAmount );
    void hateListUpdate( const CharaPtr& pChara, int32_t hateAmount );
    void hateListRemove( const CharaPtr& pChara );
    bool hateListHasActor( const CharaPtr& pChara );
    std::vector< CharaPtr > getHateList() override;
    void hateListUpdatePlayers();

    void aggro( const CharaPtr& pChara );
    void deaggro( const CharaPtr& pChara );
    void notifyPlayerDeaggro( const CharaPtr& pChara );

    void update( uint64_t tickCount ) override;
    void onTick() override;

    void onActionHostile( CharaPtr pSource, int32_t aggro ) override;

    void onDeath() override;

    void setCombatProfile( uint32_t autoAttackId, float range, uint32_t intervalMs = 2500 );
    bool isDungeonHazard() const { return m_hazard.actionId != 0; }
    uint32_t getAutoAttackId() const { return m_autoAttackId; }
    float getCombatRange() const { return m_combatRange; }
    void autoAttack( CharaPtr pTarget ) override;

    uint32_t getTimeOfDeath() const;
    void setTimeOfDeath( uint32_t timeOfDeath );

    void setPos( const Common::Vector3& pos, bool broadcastUpdate = true, bool sendPacketToSelf = false ) override;
    void setPos( float x, float y, float z, bool broadcastUpdate = true, bool sendPacketToSelf = false ) override;

    void restHp();

    void checkAggro();

    struct FirstAttack
    {
      uint8_t type;
      uint64_t id;
    };

    void setOwner( const CharaPtr& pChara );
    void markMugged() { m_mugged = true; }
    FirstAttack getFirstAttack() const;
    void setQuestOwner( Player& player );
    void setBuddyOwner( const PlayerPtr& player ) { m_buddyOwner = player; }
    void setBuddyMaxHp( uint32_t maxHp )
    {
      if( m_hp && m_maxHp )
        m_hp = std::max< uint32_t >( 1, static_cast< uint64_t >( m_hp ) * maxHp / m_maxHp );
      m_maxHp = maxHp;
    }
    PlayerPtr getBuddyOwner() const { return m_buddyOwner.lock(); }
    bool isQuestEnemy() const;
    void setQuestTriggerId( uint32_t id ) { m_questTriggerId = id; }
    uint32_t getQuestTriggerId() const { return m_questTriggerId; }
    void sendQuestClaim();

    void setLevelId( uint32_t levelId );
    uint32_t getLevelId() const;
    uint32_t getBoundInstanceId() const;

    uint32_t getFlags() const;
    bool hasFlag( uint32_t flag ) const;
    void setFlag( uint32_t flags );

    // resets all flags to the given flags
    void resetFlags( uint32_t flags );
    void removeFlag( uint32_t flag );
    void clearFlags();

    void calculateStats() override;

    uint32_t getRank() const;

    uint32_t stunDurationMs( uint32_t baseMs, uint64_t now ) const;
    void recordStun( uint64_t now );

    Common::BNpcType getBNpcType() const;

    uint32_t getLayoutId() const;

    void processGambits( uint64_t tickCount );

    uint32_t getLastRoamTargetReachedTime() const;
    void setLastRoamTargetReachedTime( uint32_t time );

    std::shared_ptr< Common::BNPCData > getInstanceObjectInfo() const;

    void setRoamTargetReached( bool reached );
    bool isRoamTargetReached() const;

    void setRoamTargetPos( const Common::Vector3& targetPos );

    void updateAggroTarget();

    const Common::Vector3& getRoamTargetPos() const;
    const Common::Vector3& getSpawnPos() const;
    float getSpawnRot() const;

    void initFsm();

    bool getCanSwapTarget();
    void setCanSwapTarget( bool value );

    void toggleNameHidden( bool hidden ) override;

  private:
    uint32_t m_bNpcBaseId;
    uint32_t m_bNpcNameId;
    World::AI::DungeonHazard m_hazard{};
    uint32_t m_autoAttackId{ 7 };
    uint32_t m_autoAttackIntervalMs{ 2500 };
    uint64_t m_facingLockedUntil{ 0 };
    uint64_t m_stunResistanceUntil{};
    uint8_t m_stunCount{};
    uint32_t m_channelingTarget{ Common::INVALID_GAME_OBJECT_ID };
    float m_combatRange{ 3.f };
    uint64_t m_weaponMain;
    uint64_t m_weaponSub;
    uint8_t m_aggressionMode;
    uint8_t m_enemyType;
    uint8_t m_onlineStatus;
    uint8_t m_pose;
    uint16_t m_modelChara;
    uint32_t m_displayFlags;
    uint32_t m_partParentId{ Common::INVALID_GAME_OBJECT_ID };
    uint8_t m_partIndex{ 0 };
    float m_partX{ 0.f };
    float m_partZ{ 0.f };
    std::array< uint8_t, 4 > m_partStates{};
    uint8_t m_level;
    uint32_t m_levelId;
    uint32_t m_rank;
    uint32_t m_boundInstanceId;
    uint32_t m_layoutId;
    uint32_t m_triggerOwnerId{ 0 };
    std::weak_ptr< Player > m_questOwner;
    std::weak_ptr< Player > m_buddyOwner;
    uint32_t m_questTriggerId{ 0 };

    uint32_t m_flags;


    BNpcBaseData m_senseData;

    Common::BNpcType m_bnpcType;

    float m_naviTargetReachedDistance;
    uint64_t m_naviLastMoveRequest{ 0 };
    bool m_naviIsPathing{ false };
    Common::Vector3 m_naviLastTarget;

    std::shared_ptr< Common::BNPCData > m_pInfo;

    uint32_t m_timeOfDeath;
    uint32_t m_lastRoamTargetReachedTime;
    bool m_roamTargetReached{ false };

    Common::Vector3 m_spawnPos;
    float m_spawnRot;
    Common::Vector3 m_roamPos;
    Common::Vector3 m_lastPos;
    float m_lastRot;
    uint64_t m_lastPosUpdate{0};

    BNpcState m_state;
    HateList m_hateList;
    bool m_canSwapTarget{ true };

    uint64_t m_naviLastUpdate;
    std::vector< Common::Vector3 > m_naviLastPath;
    uint8_t m_naviPathStep;
    Common::Vector3 m_naviTarget;

    CharaPtr m_pOwner;
    bool m_mugged{};
    FirstAttack m_firstAttack{};
    World::AI::GambitPackPtr m_pGambitPack;

    std::vector< SubActor > m_subActors;
    World::AI::Controller::ControllerUPtr m_pController;
    bool m_controllerInitialized{ false };

    std::shared_ptr< World::AI::Fsm::StateMachine > m_fsm;
  };

}// namespace Sapphire::Entity
