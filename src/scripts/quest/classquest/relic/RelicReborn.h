#pragma once

#include "quest/QuestRoute.h"
#include <Quest/Relic.h>
#include <Manager/PlayerMgr.h>

namespace Sapphire::ScriptAPI
{
  class RelicReborn : public QuestRoute
  {
  public:
    explicit RelicReborn( uint32_t id ) : QuestRoute( id ), m_weapon( *World::Relic::weapon( id ) )
    {
      constexpr auto gerolt = 1003075;
      constexpr auto rowena = 1001304;
      constexpr auto cutscene = FADE_OUT | CONDITION_CUTSCENE | HIDE_UI;
      step( 0, Trigger::Talk, gerolt, { prompt( 0 ), dialogue( 1 ) } );
      step( 1, Trigger::Talk, m_weapon.coffer, { dialogue( 2 ) } ).interact( 16 ).give( Counter::BH, 1 );
      step( 2, Trigger::Talk, gerolt, { prompt( 4 ), dialogue( 5 ) } );
      // The client requests two copies of the job's grade III materia.
      step( 3, Trigger::Talk, gerolt, { prompt( 6 ), dialogue( 7, cutscene ) } )
        .deliver( { { m_weapon.precursor, 1, false, true, m_weapon.materiaItem, 2 } } );
      awaitDuty( 4 );
      step( 5, Trigger::Talk, gerolt, { prompt( 9 ), dialogue( 10, cutscene ) } );
      step( 6, Trigger::Talk, rowena, { dialogue( 11 ) } );
      awaitDuty( 7 );
      step( 8, Trigger::Talk, rowena, { prompt( 12 ), dialogue( 13 ) } ).give( Counter::BH, 1 );
      step( 9, Trigger::Talk, gerolt, { prompt( 14 ), dialogue( 15 ) } );
      constexpr Counter normal[] = { Counter::AL, Counter::BH, Counter::BL };
      constexpr Counter ninja[] = { Counter::BL, Counter::AL, Counter::BH };
      for( size_t i = 0; i < 3; ++i )
      {
        const auto& enemy = m_weapon.enemies[ i ];
        step( 10, Trigger::Kill, enemy.base ).when( enemy.name ).count( id == 67115 ? ninja[ i ] : normal[ i ], 8 );
      }
      step( 11, Trigger::Talk, gerolt, { dialogue( 18 ) } );
      awaitDuty( 12 );
      step( 13, Trigger::Talk, gerolt, { dialogue( 22 ) } );
      step( 14, Trigger::Talk, gerolt, { prompt( 23 ), dialogue( 24, cutscene ) } )
        .deliver( { { m_weapon.unfinished, 1 } } );
      awaitDuty( 15 );
      awaitDuty( 16 );
      awaitDuty( 17 );
      step( 18, Trigger::Talk, gerolt, { prompt( 29 ), dialogue( 30 ) } );
      step( SeqFinish, Trigger::Talk, gerolt, { prompt( 31 ), rewards( 32, cutscene ) } ).deliver( { { 6267, 1 } } );
    }

    void onTalk( World::Quest& quest, Entity::Player& player, uint64_t target ) override
    {
      if( quest.getSeq() >= 10 && quest.getSeq() <= 14 && target == 1003075 )
        supplyWeapon( player );
      QuestRoute::onTalk( quest, player, target );
    }

    void onBNpcKill( World::Quest& quest, Entity::BNpc& enemy, Entity::Player& player ) override
    {
      auto main = player.getEquippedWeapon();
      if( player.getClass() == m_weapon.job && main && main->getId() == m_weapon.unfinished )
        QuestRoute::onBNpcKill( quest, enemy, player );
    }

  private:
    const World::Relic::Weapon& m_weapon;

    void onSequenceChanged( World::Quest& quest, Entity::Player& player ) override
    {
      if( quest.getSeq() == 10 )
        supplyWeapon( player );
    }

    void supplyWeapon( Entity::Player& player ) const
    {
      if( !player.getCharacterId() )
        return;
      const auto item = m_weapon.unfinished;
      auto main = player.getEquippedWeapon();
      if( ( main && main->getId() == item ) || !player.getSlotsOfItemsInInventory( item ).empty() )
        return;
      for( auto storage : { Common::ArmoryMain, Common::HandIn } )
        for( uint16_t slot = 0; slot < ( storage == Common::HandIn ? 10 : 25 ); ++slot )
          if( auto piece = player.getItemAt( storage, slot ); piece && piece->getId() == item )
            return;
      if( !player.addItem( item ) )
        World::Manager::PlayerMgr::sendServerNotice( player, "Make room for the unfinished weapon and speak with Gerolt again." );
    }
  };
}
