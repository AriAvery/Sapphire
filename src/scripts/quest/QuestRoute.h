#pragma once

#include <algorithm>
#include <array>
#include <optional>
#include <Exd/ExdData.h>
#include <Util/UtilMath.h>
#include <Inventory/Item.h>
#include <Manager/WarpMgr.h>
#include <Territory/InstanceObjectCache.h>
#include "subquest/FieldQuest.h"

namespace Sapphire::ScriptAPI
{
  // A route is shared by every player. Only the six journal bytes hold progress.
  class QuestRoute : public FieldQuest
  {
  protected:
    enum class Trigger
    {
      Talk,
      Kill,
      Fate,
      UseItem,
      Capture,
      Emote,
      AreaEmote,
      Say,
      Hit,
      Range,
      Territory,
      Duty
    };

    enum class Counter
    {
      AH, AL, BH, BL, CH, CL, DH, DL, EH, EL
    };

    struct Scene
    {
      uint16_t id;
      uint32_t flags;
      bool confirm;
      bool reward;
    };

    static Scene dialogue( uint16_t id, uint32_t flags = HIDE_HOTBAR )
    {
      return { id, flags, false, false };
    }

    static Scene prompt( uint16_t id, uint32_t flags = HIDE_HOTBAR )
    {
      return { id, flags | DISABLE_SKIP, true, false };
    }

    static Scene rewards( uint16_t id, uint32_t flags = HIDE_HOTBAR )
    {
      return { id, flags, true, true };
    }

    struct Objective
    {
      uint8_t sequence;
      Trigger trigger;
      uint32_t target;
      std::vector< Scene > scenes;
      uint32_t condition{ 0 };
      std::optional< uint32_t > action;
      uint16_t battle{ 0 };
      uint8_t bit{ 0 };
      Counter counter{ Counter::AL };
      using Quantities = std::vector< std::pair< Counter, uint8_t > >;
      Quantities pickups;
      std::vector< Counter > markers;
      bool lastEnemySeparate{ false };
      Quantities consumed;
      std::optional< uint16_t > visibleScene;
      uint8_t required{ 1 };
      std::vector< uint32_t > enemies;
      bool requiresItem{ false };
      bool weaken{ false };
      Counter requiredItem{ Counter::BH };
      bool countEachDefeat{ false };
      uint32_t guardRange{ 0 };
      uint8_t firstEnemyBit{ 0 };
      struct Delivery
      {
        uint32_t item;
        uint8_t amount;
        bool highQuality{ false };
        bool melded{ false };
        uint32_t materiaItem{ 0 };
        uint8_t materiaCount{ 1 };
      };
      std::vector< Delivery > handIn;
      bool inspect{ false };
      bool wait{ false };
      bool alternative{ false };
      uint16_t zone{ 0 };
      uint32_t range{ 0 };
      bool transit{ false };
      bool restoreAfterScene{ false };
      uint32_t equipment{ 0 };
      uint32_t alternateEquipment{ 0 };
      std::vector< uint32_t > outfit;
      uint16_t refusal{ 0 };
      Quantities items;
      std::string rewardItemName;

      // The final scene sets SKIP_FINALIZE_AUTO_FADEIN and expects a local return.
      Objective& restoreView()
      {
        restoreAfterScene = true;
        return *this;
      }

      Objective& rewardItem( const std::string& name )
      {
        rewardItemName = name;
        return *this;
      }

      Objective& when( uint32_t value )
      {
        condition = value;
        return *this;
      }

      Objective& interact( uint32_t eventAction )
      {
        action = eventAction;
        return *this;
      }

      Objective& challenge( uint16_t id )
      {
        battle = id;
        return *this;
      }

      Objective& count( Counter variable, uint8_t total, uint8_t index = 0 )
      {
        counter = variable;
        required = total;
        bit = index;
        return *this;
      }

      Objective& ambush( uint8_t offset, std::initializer_list< uint32_t > layouts )
      {
        firstEnemyBit = offset;
        enemies = layouts;
        return *this;
      }

      // Some ARR journals use a distinct nibble per site as well as a shared total.
      Objective& mark( Counter variable )
      {
        markers.push_back( variable );
        return *this;
      }

      Objective& finalWave()
      {
        lastEnemySeparate = true;
        return *this;
      }

      Objective& protectedUntilItemUse( Counter slot = Counter::BH )
      {
        requiredItem = slot;
        requiresItem = true;
        return *this;
      }

      Objective& weakenBeforeItem( Counter slot )
      {
        weaken = true;
        return protectedUntilItemUse( slot );
      }

      // Some listeners count the enemies at a site, others count the site
      // itself. In both cases the site bit is set only after the last kill.
      Objective& countDefeats( Counter variable, uint8_t site )
      {
        countEachDefeat = true;
        return count( variable, static_cast< uint8_t >( enemies.size() ), site );
      }

      Objective& deliver( std::initializer_list< Delivery > requirements, bool inspectOnly = false )
      {
        handIn = requirements;
        inspect = inspectOnly;
        return *this;
      }

      // Entering the area starts combat. The object still needs to be used afterwards.
      Objective& guardedBy( uint32_t range )
      {
        guardRange = range;
        // The client counts the guards in AL before the final rescue interaction.
        required = static_cast< uint8_t >( enemies.size() + 1 );
        return *this;
      }

      Objective& waitForTrial()
      {
        return withoutProgress();
      }

      Objective& withoutProgress()
      {
        wait = true;
        return *this;
      }

      Objective& anyTarget()
      {
        alternative = true;
        return *this;
      }

      Objective& travel( uint16_t territory, uint32_t popRange, bool travelOnly = false )
      {
        zone = territory;
        range = popRange;
        transit = travelOnly;
        return *this;
      }

      Objective& wear( uint32_t id, uint16_t scene, uint32_t alternate = 0 )
      {
        equipment = id;
        alternateEquipment = alternate;
        refusal = scene;
        return *this;
      }

      Objective& wearAll( std::initializer_list< uint32_t > items, uint16_t scene )
      {
        outfit = items;
        refusal = scene;
        return *this;
      }

      Objective& hidden( uint16_t warning )
      {
        visibleScene = warning;
        return *this;
      }

      Objective& spend( Counter variable, uint8_t amount = 1 )
      {
        consumed.emplace_back( variable, amount );
        return *this;
      }

      // Some pickups have a separate event item slot while the current sequence
      // is active. give() describes the slots after the sequence changes.
      Objective& collect( Counter variable, uint8_t amount = 1 )
      {
        pickups.emplace_back( variable, amount );
        return *this;
      }

      Objective& give( Counter variable, uint8_t quantity )
      {
        items.emplace_back( variable, quantity );
        return *this;
      }
    };

    explicit QuestRoute( uint32_t id ) : FieldQuest( id, 0, 0, 0 )
    {
    }

    Objective& step( uint8_t sequence, Trigger trigger, uint32_t target, std::initializer_list< Scene > scenes = {} )
    {
      m_steps.push_back( { sequence, trigger, target, scenes } );
      return m_steps.back();
    }

    virtual void onSequenceChanged( World::Quest& quest, Entity::Player& player )
    {
    }

    // DutyProgress advances this sequence on a matching instance clear.
    void awaitDuty( uint8_t sequence )
    {
      step( sequence, Trigger::Duty, 0 );
    }

    virtual void completed( Entity::Player& player )
    {
    }

  public:
    void onTalk( World::Quest& quest, Entity::Player& player, uint64_t actorId ) override
    {
      dispatch( quest, player, Trigger::Talk, actorId );
    }

    void onEventItem( World::Quest& quest, Entity::Player& player, uint64_t actorId ) override
    {
      for( const auto& objective : m_steps )
      {
        if( objective.requiresItem && available( quest, objective ) )
        {
          // EventItemAction selects the quest handler. Match the actual target
          // to this player's ambush, including after a despawn and retry.
          auto event = player.getEvent( getId() );
          auto zone = teriMgr().getTerritoryByGuId( player.getTerritoryId() );
          if( !event || !zone || !value( quest, objective.requiredItem ) )
            return;
          auto target = zone->getActiveBNpcByEntityId( static_cast< uint32_t >( event->getActorId() ) );
          if( !target || !target->isAlive() || target->getTriggerOwnerId() != player.getId() )
            return;
          // Several ambush sites can share one event item. Only unlock the
          // matching enemy, even if a different site is listed first.
          if( std::find( objective.enemies.begin(), objective.enemies.end(), target->getLayoutId() ) == objective.enemies.end() )
            continue;
          if( !objective.weaken || target->getHp() <= target->getMaxHp() / 2 )
            target->setInvincibilityType( Common::InvincibilityNone );
          return;
        }
        if( objective.trigger != Trigger::Capture || !available( quest, objective ) )
          continue;
        if( !quest.getUI8BH() || !captureEnemy( player, objective.target, 50 ) )
          return;
        quest.setUI8BH( quest.getUI8BH() - 1 );
        advance( quest, player, objective );
        return;
      }
      dispatch( quest, player, Trigger::UseItem, actorId );
    }

    void onEventGroundItem( World::Quest& quest, Entity::Player& player, Common::Vector3 ) override
    {
      // The action resolved the placement against this sequence's item listeners.
      // Use that same actor for both the scene and the objective, including retries.
      auto event = player.getEvent( getId() );
      if( !event || !event->getActorId() )
        return;
      const auto target = eventMgr().getActorBaseId( static_cast< uint32_t >( event->getActorId() ) );
      if( target )
        dispatch( quest, player, Trigger::UseItem, target );
    }

    void onEmote( World::Quest& quest, uint64_t actorId, uint32_t emoteId, Entity::Player& player ) override
    {
      // Location emotes have no target actor. Check the client quest marker
      // against the server's copy of the player's position.
      for( const auto& objective : m_steps )
      {
        if( objective.trigger != Trigger::AreaEmote || objective.condition != emoteId || !available( quest, objective ) )
          continue;
        auto marker = Common::Service< Data::ExdData >::ref().getRow< Excel::Level >( objective.target );
        if( !marker || marker->data().TerritoryType != player.getTerritoryTypeId() )
          continue;
        const auto& location = marker->data();
        const Common::Vector3 position{ location.TransX, location.TransY, location.TransZ };
        if( Common::Util::distance( player.getPos(), position ) <= 5.f )
        {
          dispatch( quest, player, Trigger::AreaEmote, objective.target, emoteId );
          return;
        }
      }
      dispatch( quest, player, Trigger::Emote, actorId, emoteId );
    }

    void onSay( World::Quest& quest, Entity::Player& player, uint64_t actorId, uint32_t sayId ) override
    {
      dispatch( quest, player, Trigger::Say, actorId, sayId );
    }

    void onFateCredited( World::Quest& quest, Entity::Player& player, uint32_t fateId ) override
    {
      dispatch( quest, player, Trigger::Fate, fateId );
    }

    void onEObjHit( World::Quest& quest, Entity::Player& player, uint64_t actorId, uint32_t actionId ) override
    {
      dispatch( quest, player, Trigger::Hit, actorId, actionId );
    }

    void onWithinRange( World::Quest& quest, Entity::Player& player, uint32_t eventId, uint32_t range,
                        float x, float y, float z ) override
    {
      dispatch( quest, player, Trigger::Range, range );
    }

    void onEnterTerritory( World::Quest& quest, Entity::Player& player, uint16_t param1, uint16_t param2 ) override
    {
      const auto previous = quest;
      dispatch( quest, player, Trigger::Territory, player.getTerritoryTypeId() );
      if( quest != previous )
        player.updateQuest( quest );
    }

    void onBNpcKill( World::Quest& quest, Entity::BNpc& enemy, Entity::Player& player ) override
    {
      if( enemy.getTriggerOwnerId() && enemy.getTriggerOwnerId() != player.getId() )
        return;

      for( const auto& objective : m_steps )
      {
        if( !available( quest, objective ) )
          continue;

        if( objective.trigger == Trigger::Kill && objective.target == enemy.getBNpcBaseId() &&
            ( !objective.condition || objective.condition == enemy.getBNpcNameId() ) )
        {
          advance( quest, player, objective );
          return;
        }

        if( enemy.getTriggerOwnerId() != player.getId() )
          continue;

        const auto& layouts = objective.enemies;
        const auto it = std::find( layouts.begin(), layouts.end(), enemy.getLayoutId() );
        if( it == layouts.end() )
          continue;

        const auto bit = static_cast< uint8_t >( objective.firstEnemyBit + std::distance( layouts.begin(), it ) );
        if( defeated( quest, bit ) )
          return;

        markDefeated( quest, bit );
        if( objective.guardRange )
        {
          set( quest, objective.counter, value( quest, objective.counter ) + 1 );
          return;
        }
        for( size_t i = 0; i < layouts.size(); ++i )
        {
          if( !defeated( quest, objective.firstEnemyBit + i ) )
          {
            if( objective.countEachDefeat )
              set( quest, objective.counter, value( quest, objective.counter ) + 1 );
            if( objective.lastEnemySeparate && i + 1 == layouts.size() )
              spawnRemaining( quest, player, objective );
            return;
          }
        }
        advance( quest, player, objective );
        return;
      }
    }

  private:
    // Longer ambushes can use byte D (bits 17-24) when byte F tracks distinct objectives.
    static uint8_t value( World::Quest& quest, Counter variable )
    {
      const auto index = static_cast< uint8_t >( variable );
      const auto byte = quest.getQuestData().packed.vars[ index / 2 ];
      return index % 2 ? byte & 0xF : byte >> 4;
    }

    static void set( World::Quest& quest, Counter variable, uint8_t amount )
    {
      using Setter = void ( World::Quest::* )( uint8_t );
      static constexpr Setter setters[] = {
        &World::Quest::setUI8AH, &World::Quest::setUI8AL, &World::Quest::setUI8BH, &World::Quest::setUI8BL,
        &World::Quest::setUI8CH, &World::Quest::setUI8CL, &World::Quest::setUI8DH, &World::Quest::setUI8DL,
        &World::Quest::setUI8EH, &World::Quest::setUI8EL
      };
      ( quest.*setters[ static_cast< uint8_t >( variable ) ] )( amount );
    }

    static bool defeated( World::Quest& quest, uint8_t bit )
    {
      if( bit > 16 )
        return quest.getBitFlag24( bit - 16 );
      return bit <= 8 ? quest.getBitFlag16( bit ) : quest.getBitFlag8( bit - 8 );
    }

    static void markDefeated( World::Quest& quest, uint8_t bit )
    {
      if( bit > 16 )
        quest.setBitFlag24( bit - 16, true );
      else if( bit <= 8 )
        quest.setBitFlag16( bit, true );
      else
        quest.setBitFlag8( bit - 8, true );
    }

    static bool available( World::Quest& quest, const Objective& objective )
    {
      for( const auto& [ slot, amount ] : objective.consumed )
        if( value( quest, slot ) < amount )
          return false;
      return quest.getSeq() == objective.sequence && ( !objective.bit || !quest.getBitFlag8( objective.bit ) ) &&
             std::none_of( objective.markers.begin(), objective.markers.end(),
                           [&]( Counter marker ) { return value( quest, marker ); } ) &&
             ( objective.transit || objective.wait || !objective.sequence || objective.sequence == SeqFinish ||
               value( quest, objective.counter ) < objective.required );
    }

    void dispatch( World::Quest& quest, Entity::Player& player, Trigger trigger, uint64_t target, uint32_t condition = 0 )
    {
      for( const auto& objective : m_steps )
      {
        if( objective.guardRange && trigger == Trigger::Range && objective.guardRange == target &&
            available( quest, objective ) )
        {
          spawnRemaining( quest, player, objective );
          return;
        }
        if( objective.trigger != trigger || objective.target != target || !available( quest, objective ) ||
            ( objective.condition && objective.condition != condition ) )
          continue;

        // The 3.3 quests check Hidden (614). ActionHide applies the later
        // version (1108), which represents the same Rogue ability.
        if( objective.visibleScene && !player.hasStatusEffect( 614 ) && !player.hasStatusEffect( 1108 ) )
        {
          eventMgr().playQuestScene( player, getId(), *objective.visibleScene, HIDE_HOTBAR );
          return;
        }
        if( objective.guardRange && spawnRemaining( quest, player, objective ) )
          return;

        if( trigger == Trigger::Hit && !objective.scenes.empty() && !player.getEvent( getId() ) )
          eventMgr().eventStart( player, target, getId(), Event::EventHandler::Nest, 0, 0 );

        if( objective.equipment || !objective.outfit.empty() )
        {
          auto equipped = [ & ]( uint32_t id ) {
            for( uint16_t slot = Common::GearSetSlot::Head; slot <= Common::GearSetSlot::Ring2; ++slot )
            {
              auto item = player.getItemAt( Common::GearSet0, slot );
              if( item && item->getId() == id )
                return true;
            }
            return false;
          };
          if( ( objective.equipment && !equipped( objective.equipment ) &&
                !( objective.alternateEquipment && equipped( objective.alternateEquipment ) ) ) ||
              !std::all_of( objective.outfit.begin(), objective.outfit.end(), equipped ) )
          {
            eventMgr().playQuestScene( player, getId(), objective.refusal, HIDE_HOTBAR );
            return;
          }
        }

        // Use the one-second Interacting action for unspecified object work.
        // Leave item prompts, travel and duty prompts instant. Explicit actions
        // take precedence, including .interact( 0 ) for instant interaction.
        const bool objectWork = trigger == Trigger::Talk && target >= 2000000 && target < 3000000 &&
                                objective.sequence && objective.sequence != SeqFinish &&
                                !objective.wait && !objective.zone && !objective.battle;
        if( const auto action = objective.action.value_or( objectWork ? 20u : 0u ) )
        {
          eventMgr().eventActionStart( player, getId(), action,
            [ this, &objective ]( Entity::Player& player, uint32_t eventId, uint64_t additional )
            {
              const auto slot = player.getQuestIndex( getId() );
              if( slot < 0 )
                return;
              auto& quest = player.getQuestByIndex( slot );
              if( !available( quest, objective ) )
                return;
              const auto previous = quest;
              play( quest, player, objective, 0, 0 );
              if( quest.getId() == previous.getId() && quest != previous )
                player.updateQuest( quest );
            }, nullptr, 0 );
        }
        else
          play( quest, player, objective, 0, 0 );
        return;
      }
    }

    // The trade window puts real items in HandIn. Validate the entire selection
    // before consuming any of it. An inspection leaves the items for delivery.
    bool handIn( Entity::Player& player, const Objective& objective, uint32_t choice )
    {
      if( objective.handIn.empty() )
        return true;

      std::vector< uint32_t > ids;
      for( const auto& requirement : objective.handIn )
      {
        uint32_t total = 0;
        for( uint16_t slot = 0; slot < 10; ++slot )
        {
          auto pItem = player.getItemAt( Common::HandIn, slot );
          if( !pItem || pItem->getId() != requirement.item )
            continue;
          if( requirement.highQuality && !pItem->isHq() )
            return false;
          if( requirement.melded && !pItem->materia.front().type )
            return false;
          if( requirement.materiaItem )
          {
            auto& exd = Common::Service< Data::ExdData >::ref();
            auto matches = [ & ]( const auto& meld ) {
              if( !meld.type )
                return false;
              auto row = exd.getRow< Excel::Materia >( meld.type );
              return row && meld.grade < std::size( row->data().Item ) &&
                     row->data().Item[ meld.grade ] == requirement.materiaItem;
            };
            if( std::count_if( pItem->materia.begin(), pItem->materia.end(), matches ) < requirement.materiaCount )
              return false;
          }
          total += pItem->getStackSize();
          ids.push_back( requirement.item );
        }
        if( total != requirement.amount )
          return false;
      }
      if( objective.inspect )
        return true;

      if( objective.sequence == SeqFinish )
      {
        std::map< uint32_t, uint32_t > items;
        auto& questMgr = Common::Service< World::Manager::QuestMgr >::ref();
        if( !questMgr.prepareQuestRewards( player, getId(), choice, items ) )
          return false;
      }
      return player.collectHandInItems( ids );
    }

    bool spawnRemaining( World::Quest& quest, Entity::Player& player, const Objective& objective )
    {
      bool remaining = false;
      for( size_t i = 0; i < objective.enemies.size(); ++i )
      {
        if( remaining && objective.lastEnemySeparate && i + 1 == objective.enemies.size() )
          break;
        if( !defeated( quest, objective.firstEnemyBit + i ) )
        {
          spawnEnemy( player, objective.enemies[ i ], objective.requiresItem,
                      objective.guardRange ? objective.guardRange : objective.target, objective.weaken );
          remaining = true;
        }
      }
      return remaining;
    }

    void play( World::Quest& quest, Entity::Player& player, const Objective& objective, size_t index, uint32_t choice )
    {
      if( index < objective.scenes.size() )
      {
        const auto& scene = objective.scenes[ index ];
        eventMgr().playQuestScene( player, getId(), scene.id, scene.flags,
          [ this, &objective, index, choice ]( World::Quest& quest, Entity::Player& player, const Event::SceneResult& result )
          {
            const auto& current = objective.scenes[ index ];
            if( result.errorCode != Common::EVENT_SCENE_SUCCESS || !available( quest, objective ) ||
                ( current.confirm && !confirmed( result ) ) )
              return;

            play( quest, player, objective, index + 1, current.reward ? result.getResult( 1 ) : choice );
            // Apply sequence changes and rewards before reloading the current story layer.
            if( objective.restoreAfterScene && index + 1 == objective.scenes.size() &&
                !objective.zone && !objective.battle )
              warpMgr().requestWarp( player, Common::WARP_TYPE_NORMAL, player.getPos(), player.getRot() );
          } );
        return;
      }

      if( objective.battle )
      {
        eventMgr().eventFinish( player, getId(), 0 );
        teriMgr().createAndJoinQuestBattle( player, getId(), objective.battle );
        return;
      }

      if( !objective.guardRange && spawnRemaining( quest, player, objective ) )
        return;

      if( objective.wait || !handIn( player, objective, choice ) )
        return;

      if( objective.zone )
      {
        auto pRange = Common::Service< InstanceObjectCache >::ref().getPopRangeInfo( objective.range );
        if( !pRange )
          return;
        if( player.getTerritoryTypeId() == objective.zone )
          warpMgr().requestWarp( player, Common::WarpType::WARP_TYPE_NORMAL_POS, pRange->m_pos, pRange->m_rotation );
        else
        {
          auto pZone = teriMgr().getTerritoryByTypeId( objective.zone );
          if( !pZone )
            pZone = teriMgr().createTerritoryInstance( objective.zone );
          if( !pZone )
            return;
          warpMgr().requestMoveTerritory( player, Common::WarpType::WARP_TYPE_NORMAL, pZone->getGuId(),
                                          pRange->m_pos, pRange->m_rotation );
        }
        if( objective.transit )
          return;
      }

      if( objective.sequence == SeqFinish || m_steps.size() == 1 )
      {
        player.finishQuest( getId(), choice );
        if( player.isQuestCompleted( getId() ) )
          completed( player );
        return;
      }
      advance( quest, player, objective );
    }

    // A counter or one of several parallel objectives can finish before
    // the sequence changes. Use the listener's journal row, not step order.
    void notifyProgress( Entity::Player& player, const Objective& objective, uint8_t count )
    {
      auto row = Common::Service< Data::ExdData >::ref().getRow< Excel::Quest >( getId() );
      if( !row )
        return;
      const auto& sheet = row->data();
      for( const auto& listener : sheet.EventListener )
      {
        if( listener.Sequence != objective.sequence ||
            ( objective.trigger == Trigger::Capture ? listener.Event != 8 : listener.Listener != objective.target ) ||
            listener.Todo >= std::size( sheet.QuestTodo ) )
          continue;
        const auto& todo = sheet.QuestTodo[ listener.Todo ];
        if( todo.TodoSequence != objective.sequence )
          continue;
        if( objective.required > 1 && !objective.guardRange && todo.CountableNum != 1 )
          eventMgr().sendEventNotice( player, getId(), listener.Todo, 2, count, objective.required );
        else if( count == objective.required )
          eventMgr().sendEventNotice( player, getId(), listener.Todo );
        return;
      }
    }

    void advance( World::Quest& quest, Entity::Player& player, const Objective& objective )
    {
      if( !objective.rewardItemName.empty() &&
          !World::Manager::QuestMgr::giveQuestRewardItem( player, getId(), objective.rewardItemName ) )
        return;

      if( objective.bit )
        quest.setBitFlag8( objective.bit, true );
      for( auto marker : objective.markers )
        set( quest, marker, 1 );

      if( objective.sequence && !objective.alternative )
      {
        const uint8_t count = value( quest, objective.counter ) + 1;
        set( quest, objective.counter, count );
        if( objective.required > 1 )
          notifyProgress( player, objective, count );
        for( const auto& [ slot, amount ] : objective.pickups )
          set( quest, slot, count * amount );
        for( const auto& [ slot, amount ] : objective.consumed )
          set( quest, slot, value( quest, slot ) - amount );
        for( const auto& other : m_steps )
        {
          // Item prompts and other informational scenes never advance a counter.
          if( other.sequence == objective.sequence && !other.transit && !other.wait &&
              value( quest, other.counter ) < other.required )
          {
            if( objective.required == 1 )
              notifyProgress( player, objective, count );
            return;
          }
        }
      }

      uint8_t next = SeqFinish;
      for( const auto& other : m_steps )
      {
        if( other.sequence > objective.sequence && other.sequence < next )
          next = other.sequence;
      }
      quest.setUI8A( 0 );
      quest.setUI8B( 0 );
      quest.setUI8C( 0 );
      quest.setUI8D( 0 );
      quest.setUI8E( 0 );
      quest.setUI8F( 0 );
      for( const auto& [ variable, quantity ] : objective.items )
        set( quest, variable, quantity );
      quest.setSeq( next );
      onSequenceChanged( quest, player );
    }

    std::vector< Objective > m_steps;
  };
}
