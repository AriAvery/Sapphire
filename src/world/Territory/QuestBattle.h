#ifndef SAPPHIRE_QUESTBATTLE_H
#define SAPPHIRE_QUESTBATTLE_H

#include "Territory.h"
#include "Event/Director.h"
#include <ForwardsCommon.h>
#include <Exd/Structs.h>

namespace Sapphire::Data
{
  struct QuestBattle;
}

namespace Sapphire
{
  class QuestBattle : public Event::Director, public Territory
  {
  public:
    QuestBattle( std::shared_ptr< Excel::ExcelStruct< Excel::QuestBattle > > pBattleDetails,
                 uint16_t territoryType,
                 uint32_t guId,
                 const std::string& internalName,
                 const std::string& contentName,
                 uint32_t questBattleId, uint32_t questId );

    virtual ~QuestBattle() = default;

    bool init() override;

    void onBeforePlayerZoneIn( Entity::Player& player ) override;

    void onPlayerZoneIn( Entity::Player& player ) override;

    void onLeaveTerritory( Entity::Player& player ) override;

    void onFinishLoading( Entity::Player& player ) override;

    void onInitDirector( Entity::Player& player ) override;

    void onDirectorSync( Entity::Player& player ) override;

    void onUpdate( uint64_t tickCount ) override;

    void onTalk( Entity::Player& player, uint32_t eventId, uint64_t actorId );

    void onEnterTerritory( Entity::Player& player, uint32_t eventId, uint16_t param1, uint16_t param2 ) override;

    void onAddEObj( Entity::EventObjectPtr object ) override;

    void onEventHandlerOrder( Entity::Player& player, uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3,
                              uint32_t arg4 ) override;

    void onEnterSceneFinish( Entity::Player& player );

    void setVar( uint8_t index, uint8_t value );

    void setSequence( uint8_t value );

    void setFlags( uint8_t value );

    void startQte();

    void startEventCutscene();

    void endEventCutscene();

    uint32_t getQuestId() const;

    void addDutyEffect( const std::shared_ptr< StatusEffect::StatusEffect >& effect );

    void fail();
    void success( uint16_t scene = 6 );

    void setTimeline( const std::string& path, uint16_t introScene = 1 );
    void playTransition( uint16_t scene, uint8_t sequence, uint32_t warpRange = 0 );

    uint32_t getCountEnemyBNpc();

    void clearDirector( Entity::Player& player );

    Event::Director::DirectorState getState() const;

    std::shared_ptr< Excel::ExcelStruct< Excel::QuestBattle > > getQuestBattleDetails() const;

    uint32_t getQuestBattleId() const;

    Entity::EventObjectPtr getEObjByName( const std::string& name );

    /*! number of milliseconds after all players are ready for the instance to commence (spawn circle removed) */
    const uint32_t instanceStartDelay = 1250;

    Entity::PlayerPtr getPlayerPtr();

  private:
    std::shared_ptr< Excel::ExcelStruct< Excel::QuestBattle > > m_pBattleDetails;
    uint32_t m_questBattleId;
    uint32_t m_questId;
    Event::Director::DirectorState m_state;

    void stopTimeline();
    void completeDuty( Entity::Player& player );

    std::string m_timelinePath;
    uint16_t m_introScene{ 1 };
    uint8_t m_pendingSequence{ 0 };
    std::vector< std::weak_ptr< StatusEffect::StatusEffect > > m_dutyEffects;
    uint64_t m_instanceExpireTime{ 0 };
    uint64_t m_instanceCommenceTime;
    uint64_t m_instanceFailTime;

    std::map< std::string, Entity::EventObjectPtr > m_eventObjectMap;
    std::unordered_map< uint32_t, Entity::EventObjectPtr > m_eventIdToObjectMap;
    Entity::PlayerPtr m_pPlayer;

  };

}
#endif
