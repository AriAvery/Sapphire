#pragma once

#include "ForwardsZone.h"

namespace Sapphire::Event
{

  struct SceneResult
  {
  public:
    uint64_t actorId;
    uint32_t eventId;
    uint16_t sceneId;
    uint8_t errorCode;
    uint8_t numOfResults;
    std::vector< uint32_t > results;
    std::string resultString;
    uint64_t intResult;

    uint32_t getResult( uint32_t index ) const;
  };

  struct QuestSceneResult
  {
  public:
    uint64_t actorId;
    uint32_t eventId;
    uint16_t sceneId;
    uint8_t errorCode;
    uint8_t numOfResults;
    std::vector< uint32_t > results;

    uint32_t getResult( uint32_t index ) const;
  };

  using SceneParams = std::unordered_map< uint16_t, std::vector< uint32_t > >;

  struct ScenePlayParam
  {
  public:
    SceneParams params;

    void setParam( uint16_t sceneId, uint32_t value );
    void setParams( uint16_t sceneId, std::vector< uint32_t > values );
    std::vector< uint32_t > *getParams( uint16_t sceneId );
  };

  class EventHandler
  {
  public:
    enum EventType : uint8_t
    {
      Talk = 1,
      Emote = 2,
      DistanceBelow = 3,
      DistanceOver = 4,
      BattleReward = 5,
      Craft = 6,
      Nest = 7,
      Item = 8,
      Drop = 9,
      WithinRange = 10,
      OutsideRange = 11,
      GameStart = 12,
      GameProgress = 13,
      Unknown = 14,
      EnterTerritory = 15,
      GameComeBack = 17,
      ActionResult = 18,
      MateriaCraft = 19,
      Fishing = 20,
      UI = 21,
      Housing = 22,
      Say = 23,
      TableGame = 24,
    };

    enum EventHandlerType : uint16_t
    {
      Quest = 0x0001,
      Warp = 0x0002,
      GatheringPoint = 0x0003, // Came up in the client with "Begin" unsure that means
      Shop = 0x0004,
      Aetheryte = 0x0005,
      GuildLeveAssignment = 0x0006,
      DefaultTalk = 0x0009,
      Crafting = 0x000A,
      CustomTalk = 0x000B,
      CompanyLeveOfficer = 0x000C,
      Array = 0x000D,
      CraftLeve = 0x000E,
      GimmickAccessor = 0x000F,
      GimmickBill = 0x0010,
      GimmickRect = 0x0011,
      ChocoboTaxiStand = 0x0012,
      Opening = 0x0013,
      ExitRange = 0x0014,
      Fish = 0x0015,
      GCShop = 0x0016,
      GuildOrderGuide = 0x0017,
      GuildOrderOfficer = 0x0018,
      ContentNpc = 0x0019,
      Story = 0x001A,
      SpecialShop = 0x001B,
      BahamutGuide = 0x001C,
      InstanceContentGuide = 0x001D,
      HousingAethernet = 0x001E,
      SwitchTalk = 0x001F,
      Adventure = 0x0020,
      DailyQuestSupply = 0x0021,
      TripleTriad = 0x0023,
      AetherCurrent = 0x002B,
      ICDirector = 0x8003,
      QuestBattleDirector = 0x8006,
    };

    enum class QuestAvailability : uint8_t
    {
      Invisible,
      Available,
      Locked
    };

    using SceneReturnCallback = std::function< void( Entity::Player&, const SceneResult& ) >;
    using SceneYieldCallback = std::function< std::vector< uint32_t >(
      Entity::Player&, uint8_t, const std::vector< uint32_t >& ) >;
    using SceneStringYieldCallback = std::function< std::vector< uint32_t >(
      Entity::Player&, uint8_t, const std::string& ) >;
    using QuestSceneReturnCallback = std::function< void( World::Quest&, Entity::Player&, const SceneResult& ) >;
    using SceneChainCallback = std::function< void( Entity::Player& ) >;
    using QuestSceneChainCallback = std::function< void( World::Quest&, Entity::Player& ) >;
    using EventFinishCallback = std::function< void( Entity::Player&, uint64_t ) >;

    EventHandler( uint64_t actorId, uint32_t eventId, EventType eventType, uint32_t eventParam );

    ~EventHandler()
    {
    }

    uint64_t getActorId() const;

    uint32_t getId() const;

    uint16_t getType() const;

    uint16_t getEntryId() const;

    uint8_t getEventType() const;

    uint32_t getEventParam() const;

    enum class SceneState : uint8_t
    {
      Idle,
      Playing,
      Cutscene,
      WaitingForWarp,
      EventAction
    };

    bool hasPlayedScene() const { return m_sceneState != SceneState::Idle; }
    uint16_t getSceneId() const { return m_sceneId; }
    bool isCutscene() const { return m_sceneState == SceneState::Cutscene; }
    bool isEventAction() const { return m_sceneState == SceneState::EventAction; }
    void setSceneState( SceneState state, uint16_t sceneId = 0 )
    {
      m_sceneYieldCallback = nullptr;
      m_sceneStringYieldCallback = nullptr;
      m_sceneState = state;
      m_sceneId = sceneId;
    }

    bool acceptsReturn( uint16_t sceneId ) const
    {
      return ( m_sceneState == SceneState::Playing || isCutscene() ) && m_sceneId == sceneId;
    }

    SceneReturnCallback getEventReturnCallback() const;

    void setSceneYieldCallback( SceneYieldCallback callback ) { m_sceneYieldCallback = std::move( callback ); }
    const SceneYieldCallback& getSceneYieldCallback() const { return m_sceneYieldCallback; }
    void setSceneStringYieldCallback( SceneStringYieldCallback callback ) { m_sceneStringYieldCallback = std::move( callback ); }
    const SceneStringYieldCallback& getSceneStringYieldCallback() const { return m_sceneStringYieldCallback; }

    void setEventReturnCallback( SceneReturnCallback callback );

    QuestSceneReturnCallback getQuestEventReturnCallback() const;

    void setQuestEventReturnCallback( QuestSceneReturnCallback callback );

    SceneChainCallback getSceneChainCallback() const;

    void setSceneChainCallback( SceneChainCallback callback );

    QuestSceneChainCallback getQuestSceneChainCallback() const;

    void setQuestSceneChainCallback( QuestSceneChainCallback callback );

    EventFinishCallback getEventFinishCallback() const;

    void setEventFinishCallback( EventFinishCallback callback );

    bool hasNestedEvent() const;

    void removeNestedEvent();

    ScenePlayParam *getScenePlayParams();

  protected:
    uint64_t m_actorId;
    uint32_t m_eventId;
    uint16_t m_entryId;
    uint16_t m_type;
    uint8_t m_eventType;
    uint32_t m_eventParam;
    ScenePlayParam m_scenePlayParams;
    EventHandlerPtr m_pNestedEvent;
    uint16_t m_sceneId{ 0 };
    SceneState m_sceneState = SceneState::Idle;
    SceneReturnCallback m_returnCallback;
    SceneYieldCallback m_sceneYieldCallback;
    SceneStringYieldCallback m_sceneStringYieldCallback;
    SceneChainCallback m_chainCallback;
    QuestSceneChainCallback m_questChainCallback;
    EventFinishCallback m_finishCallback;
    QuestSceneReturnCallback m_questReturnCallback;
  };

}
