#pragma once

#include <optional>

#include <ForwardsZone.h>
#include <Common.h>
#include "ActionLut.h"

namespace Sapphire::World::Action
{
  class ActionResultBuilder
  {
  public:
    ActionResultBuilder( Entity::CharaPtr source, uint32_t actionId, float aggroModifier, uint32_t resultId, uint32_t requestId );
    void setItemKey( uint32_t key ) { m_itemKey = key; }
    void setMainTarget( uint32_t target ) { m_mainTarget = target; }
    void setBallistaId( uint32_t actorId ) { m_ballistaId = actorId; }
    void setCastActorId( uint32_t actorId ) { m_castActorId = actorId; }
    void setCastPosition( const Common::Vector3& pos, uint16_t rotation )
    {
      m_castPosition = pos;
      m_castRotation = rotation;
    }

    void heal( Entity::CharaPtr& effectTarget, Entity::CharaPtr& healingTarget, uint32_t amount,
               Common::CalcResultType hitType = Common::CalcResultType::TypeRecoverMp,
               Common::ActionResultFlag flag = Common::ActionResultFlag::None );

    void restoreMP( Entity::CharaPtr& effectTarget, Entity::CharaPtr& restoringTarget, uint32_t amount,
                    Common::ActionResultFlag flag = Common::ActionResultFlag::None );

    void fixedDamage( Entity::CharaPtr& target, uint32_t amount );
    void restoreTP( Entity::CharaPtr& effectTarget, uint16_t amount );

    void damage( Entity::CharaPtr& effectTarget, Entity::CharaPtr& damagingTarget, uint32_t amount,
                 Common::CalcResultType hitType = Common::CalcResultType::TypeDamageHp,
                 Common::ActionResultFlag flag = Common::ActionResultFlag::None );

    void startCombo( Entity::CharaPtr& target, uint16_t actionId );

    void knockback( Entity::CharaPtr& target, uint32_t kbExdKey, float offset );

    void comboSucceed( Entity::CharaPtr& target );

    void applyStatusEffect( Entity::CharaPtr& target, uint16_t statusId, uint32_t duration, uint8_t param, bool shouldOverride = false );
    void applyStatusEffect( Entity::CharaPtr& target, uint16_t statusId, uint32_t duration, uint8_t param, const std::vector< World::Action::StatusModifier >& modifiers,
                            uint32_t flag = 0, bool statusToSource = false, bool shouldOverride = false, const World::Action::GroundAOE& groundAOE = {} );
    void applyStatusEffectSelf( uint16_t statusId, uint32_t duration, uint8_t param, bool shouldOverride = false );
    void applyStatusEffectSelf( uint16_t statusId, uint32_t duration, uint8_t param, const std::vector< World::Action::StatusModifier >& modifiers,
                                uint32_t flag = 0, bool shouldOverride = false, const World::Action::GroundAOE& groundAOE = {} );
    void replaceStatusEffect( Sapphire::StatusEffect::StatusEffectPtr& pOldStatus, Entity::CharaPtr& target, uint16_t statusId, uint32_t duration, uint8_t param,
                              const std::vector< StatusModifier >& modifiers, uint32_t flag = 0, bool statusToSource = false, const World::Action::GroundAOE& groundAOE = {} );
    void replaceStatusEffectSelf( Sapphire::StatusEffect::StatusEffectPtr& pOldStatus, uint16_t statusId, uint32_t duration, uint8_t param,
                                  const std::vector< World::Action::StatusModifier >& modifiers, uint32_t flag = 0, const World::Action::GroundAOE& groundAOE = {} );
    void revive( Entity::CharaPtr& target );
    void mount( Entity::CharaPtr& target, uint16_t mountId );

    void sendActionResults( const std::vector< Entity::CharaPtr >& targetList );

    // Consumes one packet's results and schedules their impact tasks.
    Network::Packets::FFXIVPacketBasePtr createActionResultPacket( const std::vector< Entity::CharaPtr >& targetList );

  private:
    void addResultToActor( Entity::CharaPtr& chara, ActionResultPtr result );

    uint32_t m_actionId;
    uint32_t m_itemKey{};
    float m_aggroModifier;
    uint32_t m_requestId;
    uint32_t m_resultId;

    bool m_applyHealAggro { true };
    bool m_applyStatusAggro { true };
    Entity::CharaPtr m_sourceChara;
    std::optional< uint32_t > m_castActorId;
    std::optional< uint32_t > m_ballistaId;
    std::optional< Common::Vector3 > m_castPosition;
    std::optional< uint32_t > m_mainTarget;
    uint16_t m_castRotation{};
    std::unordered_map< Entity::CharaPtr, std::vector< ActionResultPtr > > m_actorResultsMap;
  };

}// namespace Sapphire::World::Action
