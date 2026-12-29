#pragma once

#include "../subquest/FieldQuest.h"

namespace Sapphire::ScriptAPI
{
  class CompanyRecruitment : public FieldQuest
  {
  public:
    CompanyRecruitment( uint32_t questId, uint32_t officer, uint32_t personnel, uint32_t crewman,
                        uint16_t battle, uint16_t rewardScene ) :
      FieldQuest( questId, officer, personnel, rewardScene, TurnIn::Talk, Offer::Combined ),
      m_personnel( personnel ),
      m_crewman( crewman ),
      m_battle( battle )
    {
    }

    void onTalk( World::Quest& quest, Entity::Player& player, uint64_t actorId ) override
    {
      if( player.getGc() )
        return;

      if( quest.getSeq() == Seq1 && actorId == m_personnel )
        eventMgr().playQuestScene( player, getId(), 1, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI,
                                   bindSceneReturn( &CompanyRecruitment::onBriefing ) );
      else if( quest.getSeq() == Seq2 && actorId == m_crewman )
        eventMgr().playQuestScene( player, getId(), 5, HIDE_HOTBAR, bindSceneReturn( &CompanyRecruitment::onRescue ) );
      else
        FieldQuest::onTalk( quest, player, actorId );
    }

  private:
    void onBriefing( World::Quest& quest, Entity::Player& player, const Event::SceneResult& result )
    {
      if( quest.getSeq() == Seq1 && result.errorCode == Common::EVENT_SCENE_SUCCESS )
        quest.setSeq( Seq2 );
    }

    void onRescue( World::Quest& quest, Entity::Player& player, const Event::SceneResult& result )
    {
      if( quest.getSeq() != Seq2 || !confirmed( result ) )
        return;

      Common::Service< World::Manager::TerritoryMgr >::ref().createAndJoinQuestBattle( player, getId(), m_battle );
    }

    const uint32_t m_personnel;
    const uint32_t m_crewman;
    const uint16_t m_battle;
  };
}
