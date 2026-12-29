#include "Workshop.h"
#include "Spiritbond.h"
#include "FreeCompany/FcBonuses.h"
#include "OfflineMode.h"
#include "OfflineRules.h"
#include "Quest/Ixal.h"
#include "Quest/Relic.h"

#include <Actor/Player.h>
#include <Exd/ExdData.h>
#include <Inventory/Item.h>
#include <Manager/PlayerMgr.h>
#include <Manager/ShopMgr.h>
#include <Logging/Logger.h>
#include <Network/CommonActorControl.h>
#include <Network/Util/PacketUtil.h>
#include <Service.h>
#include <Util/Util.h>
#include <Util/UtilMath.h>
#include <WorldServer.h>

#include <algorithm>
#include <fstream>
#include <filesystem>
#include <set>
#include <map>
#include <nlohmann/json.hpp>
#include <sstream>

namespace Sapphire::World::Workshop
{
  namespace
  {
    struct Node
    {
      uint16_t territory;
      uint32_t base;
      Common::Vector3 position;
      uint8_t attempts = 4;
    };

    struct Activity
    {
      uint64_t ready = 0;
      uint64_t nextHint = 0;
      // Node templates are shared by multiple distinct positions.
      std::map< const Node*, uint64_t > depleted;
      std::map< const Node*, uint8_t > strikes;
      std::set< uint32_t > completed;
      bool loaded{ false };
      uint32_t recipe{ 0 };
      uint32_t remaining{ 0 };
      uint64_t territory{ 0 };
      Common::Vector3 origin{};
    };

    std::unordered_map< uint32_t, Activity > activities;

    Data::ExdData& exd()
    {
      return Common::Service< Data::ExdData >::ref();
    }

    std::string name( uint32_t id )
    {
      auto pItem = exd().getRow< Excel::Item >( id );
      return pItem ? pItem->getString( pItem->data().Text.SGL ) : std::to_string( id );
    }

    void reply( Entity::Player& player, const std::string& text )
    {
      Logger::debug( "Workshop: {}", text );
      Network::Util::Packet::sendChat( player, Common::ChatType::SystemMessage, text );
    }

    uint32_t stock( Entity::Player& player, uint32_t id )
    {
      uint32_t count = 0;
      for( const auto& [ bag, slot ] : player.getSlotsOfItemsInInventory( id ) )
      {
        auto pItem = player.getItemAt( bag, slot );
        if( pItem && !pItem->isHq() )
          count += pItem->getStackSize();
      }
      return count;
    }

    void company( Entity::Player& player, const std::string& option )
    {
      const auto gc = player.getGc();
      if( !gc || gc > player.getGcRankArray().size() )
        return reply( player, "Enlist in a Grand Company first." );

      const auto rank = player.getGcRankArray()[ gc - 1 ];
      const auto currency = static_cast< Common::CurrencyType >( Common::StormSeal + gc - 1 );
      const auto balance = player.getCurrency( currency );
      auto& shops = Common::Service< Manager::ShopMgr >::ref();
      constexpr uint32_t issuanceCost = 200;
      constexpr uint32_t issuances[] = { 6017, 6018, 6019 };
      const auto item = issuances[ gc - 1 ];

      if( option == "issuance" )
      {
        if( !rank || player.hasMount( 1 ) || stock( player, item ) )
          return reply( player, "You cannot purchase another chocobo issuance." );
        if( balance < issuanceCost )
          return reply( player, "You need 200 company seals for a chocobo issuance." );
        // The issuance is subrow 6 in the first materiel category of each company.
        if( shops.exchangeSeals( player, 0x160000 + gc, 1 + 9 * ( gc - 1 ), 6, item, 1, issuanceCost ) !=
            Manager::ShopMgr::ExchangeResult::Success )
          return reply( player, "Make room in your inventory first." );
        return reply( player, "Purchased " + name( item ) + "." );
      }

      if( option == "promote" )
      {
        if( !shops.promote( player ) )
        {
          auto current = exd().getRow< Excel::GrandCompanyRank >( rank );
          if( current && rank < 9 && balance < current->data().NextCS )
            return reply( player, "Promotion requires " + std::to_string( current->data().NextCS ) + " company seals." );
          return reply( player, "Talk to your personnel officer about promotion requirements." );
        }
        return reply( player, "You have been promoted to rank " + std::to_string( rank + 1 ) + "." );
      }

      reply( player, "Rank " + std::to_string( rank ) + " with " + std::to_string( balance ) +
                     " company seals. Use !company promote or !company issuance." );
    }

    const std::vector< Node >& nodes()
    {
      static const auto list = [] {
        std::vector< Node > result;
        std::ifstream input( "data/xiv_offline/gathering.json" );
        if( !input )
          return result;
        // The offline locations identify a base, not an individual handler.
        // Prefer territory-specific rows and only use an unambiguous count.
        using Key = std::pair< int32_t, int32_t >;
        std::map< Key, uint8_t > counts;
        for( const auto& [ id, node ] : exd().getRows< Excel::GatheringPoint >() )
        {
          const auto& point = node->data();
          if( !point.Count )
            continue;
          auto [ it, added ] = counts.emplace( Key{ point.AreaId, point.BaseId }, point.Count );
          if( !added && it->second != point.Count )
            it->second = 0;
        }
        const auto data = nlohmann::json::parse( input );
        for( const auto& row : data )
        {
          const auto& pos = row.at( "position" );
          result.push_back( { row.at( "territory" ), row.at( "base" ), { pos.at( 0 ), pos.at( 1 ), pos.at( 2 ) } } );
          auto& node = result.back();
          auto found = counts.find( { node.territory, node.base } );
          if( found == counts.end() )
            found = counts.find( { 1, node.base } );
          if( found != counts.end() && found->second )
            node.attempts = found->second;
        }
        return result;
      }();
      return list;
    }

    void gather( Entity::Player& player, Activity& state, uint32_t item, uint64_t now )
    {
      // What's in the Dish uses the Rhotano Privateer forecastle. FishingSpot
      // 107 on map 17 is (1950, 1100) with a 100% scale and no offset.
      if( ( !item || item == 2001889 ) && player.getClass() == Common::ClassJob::Fisher &&
          player.getTerritoryTypeId() == 137 )
      {
        auto quest = player.getQuest( 67662 - 65536 );
        if( quest && quest->getSeq() == 1 )
        {
          if( Common::Util::distance( player.getPos(), { 926.f, 21.f, 76.f } ) > 40.f )
            return reply( player, "Fish from the bow of the Rhotano privateer." );
          quest->setUI8BH( 1 );
          quest->setSeq( 255 );
          player.updateQuest( *quest );
          state.ready = now + 2500;
          return reply( player, "You caught a fresh haddock. Return to Espan." );
        }
      }

      for( const auto& request : Ixal::requests )
      {
        if( request.job != player.getClass() || ( item && item != request.item && item != request.second ) )
          continue;
        auto quest = player.getQuest( request.quest );
        if( !quest || quest->getSeq() != request.sequence )
          continue;
        auto marker = exd().getRow< Excel::Level >( request.marker );
        if( !marker || marker->data().TerritoryType != player.getTerritoryTypeId() )
          continue;
        const auto& point = marker->data();
        if( Common::Util::distance( player.getPos(), { point.TransX, point.TransY, point.TransZ } ) > 60.f )
          continue;
        if( !item )
          return reply( player, "Ixal request: !gather " + std::to_string( request.item ) +
                        ( request.second ? " or !gather " + std::to_string( request.second ) : "" ) );
        if( !Ixal::gather( *quest, request, item ) )
          return reply( player, "You have enough of this material." );
        player.updateQuest( *quest );
        state.ready = now + 2500;
        return reply( player, quest->getSeq() == request.sequence ? "Gathered an Ixal quest material." :
                                                                  "Materials gathered. Return to the client." );
      }

      const Node* nearest = nullptr;
      float distance = 10000.f;
      for( const auto& node : nodes() )
      {
        if( node.territory != player.getTerritoryTypeId() )
          continue;
        auto pBase = exd().getRow< Excel::GatheringPointBase >( node.base );
        if( !pBase || ( pBase->data().Type < 2 ? Common::ClassJob::Miner : Common::ClassJob::Botanist ) != player.getClass() )
          continue;
        const auto range = Common::Util::distance( player.getPos(), node.position );
        if( range < distance )
        {
          nearest = &node;
          distance = range;
        }
      }
      if( !nearest )
        return reply( player, "No gathering points for your current class in this area." );
      if( distance > 12.f )
      {
        const auto delta = nearest->position - player.getPos();
        return reply( player, "Nearest point: " + std::to_string( static_cast< int >( std::abs( delta.x ) ) ) +
          ( delta.x > 0 ? " yalms east, " : " yalms west, " ) +
          std::to_string( static_cast< int >( std::abs( delta.z ) ) ) + ( delta.z > 0 ? " south." : " north." ) );
      }
      if( state.depleted[ nearest ] > now )
        return reply( player, "This point is depleted. Try again in a minute." );

      auto pBase = exd().getRow< Excel::GatheringPointBase >( nearest->base );
      std::string options = "Use !gather <item>.";
      for( const auto key : pBase->data().GatheringItemId )
      {
        if( key <= 0 )
          continue;
        auto pRow = exd().getRow< Excel::GatheringItem >( key );
        if( !pRow || pRow->data().ItemId <= 0 || pRow->data().ItemId >= 2000000 )
          continue;
        const auto id = static_cast< uint32_t >( pRow->data().ItemId );
        const auto level = pRow->data().Level;
        options += " " + std::to_string( id ) + " " + name( id ) + " Lv." + std::to_string( level );
        if( item != id )
          continue;
        if( level > player.getLevel() )
          return reply( player, "Your gathering level is too low." );
        if( !player.addItem( id, 1 ) )
          return reply( player, "No room for this item." );
        if( ++state.strikes[ nearest ] >= nearest->attempts )
        {
          state.strikes[ nearest ] = 0;
          state.depleted[ nearest ] = now + 60000;
        }
        state.ready = now + 2500;
        player.gainSpiritbond( Spiritbond::Activity::Gather, level );
        Common::Service< Manager::PlayerMgr >::ref().onGainExp( player,
          OfflineRules::scale( level * 20, OfflineRules::get().gatheringExp ), Manager::PlayerMgr::ExpSource::Trade );
        return;
      }
      reply( player, options );
    }

    // The 3.3 Recipe sheet uses a 96-byte row. Read logical columns instead
    // of applying the older 88-byte packed Recipe layout.
    int32_t column( const std::vector< xiv::exd::Field >& fields, size_t index )
    {
      return std::visit( []( auto value ) -> int32_t {
        if constexpr( std::is_integral_v< decltype( value ) > )
          return static_cast< int32_t >( value );
        return 0;
      }, fields.at( index ) );
    }

    struct Recipe
    {
      int job;
      int level;
      uint32_t product;
      uint32_t quantity;
      bool quick;
      bool special;
      bool relic;
      bool hq;
      std::map< uint32_t, uint32_t > materials;
    };

    const std::map< uint32_t, Recipe >& catalogue()
    {
      static const auto list = [] {
        std::map< uint32_t, Recipe > result;
        auto& sheet = exd().getExdData()->get_category( "Recipe" ).get_data( xiv::exd::Language::en );
        for( const auto& [ key, row ] : sheet.get_rows() )
        {
          if( !key || row.size() != 42 )
            continue;
          const auto jobIndex = column( row, 1 );
          const auto level = column( row, 2 );
          const auto product = column( row, 3 );
          const auto quantity = column( row, 4 );
          if( product <= 0 )
            continue;
          const auto* pIxal = Ixal::recipe( product );
          const bool normal = !pIxal && level >= 1 && level <= 50 && quantity > 0 &&
                              !column( row, 25 ) && !column( row, 26 ) && !column( row, 32 ) &&
                              !column( row, 33 ) && !column( row, 36 ) && !column( row, 39 ) &&
                              !column( row, 40 ) && !column( row, 41 );
          const bool special = pIxal &&
                               jobIndex >= 0 && jobIndex < 8 &&
                               column( row, 26 ) == 1056 + jobIndex &&
                               column( row, 39 ) == static_cast< int32_t >( pIxal->status ) &&
                               column( row, 40 ) == Ixal::Gloves &&
                               column( row, 5 ) == static_cast< int32_t >( pIxal->material ) &&
                               column( row, 6 ) == 1 &&
                               ( ( column( row, 38 ) != 0 ) == pIxal->hq ) &&
                               column( row, 4 ) == 1;
          constexpr uint32_t relicPrecursors[] = { 1810, 1670, 1740, 1879, 2102,
                                                   2049, 1949, 2202, 2201, 9224 };
          const bool relicPrecursor = std::find( std::begin( relicPrecursors ), std::end( relicPrecursors ),
                                                 product ) != std::end( relicPrecursors );
          const bool relicHigh = product >= 9510 && product <= 9517;
          const bool relic = jobIndex >= 0 && jobIndex < 8 && quantity == 1 &&
                             !column( row, 39 ) && !column( row, 40 ) && !column( row, 41 ) &&
                             ( ( relicPrecursor && level == 55 && !column( row, 26 ) ) ||
                               ( relicHigh && level == 90 && column( row, 26 ) == 1000 + jobIndex ) );
          if( !normal && !special && !relic )
            continue;

          Recipe recipe{ jobIndex + static_cast< int >( Common::ClassJob::Carpenter ),
                         relic ? 50 : level,
                         static_cast< uint32_t >( product ), static_cast< uint32_t >( quantity ),
                         !special && !relic && column( row, 37 ) && !column( row, 34 ) && !column( row, 35 ),
                         special, relic, ( special && pIxal->hq ) || ( relic && relicHigh ), {} };
          for( size_t i = 5; i < 21; i += 2 )
            if( column( row, i ) > 0 && column( row, i + 1 ) > 0 )
              recipe.materials[ column( row, i ) ] += column( row, i + 1 );
          for( size_t i : { 21, 23 } )
            if( column( row, i ) >= 0 && column( row, i + 1 ) > 0 )
              recipe.materials[ column( row, i ) + 2 ] += column( row, i + 1 );

          if( !recipe.materials.empty() )
            result.emplace( key, std::move( recipe ) );
        }
        return result;
      }();
      return list;
    }

    std::string recipeLog( const Entity::Player& player )
    {
      return "../../../local/workshop/" + std::to_string( player.getCharacterId() ) + ".recipes";
    }

    void loadRecipes( const Entity::Player& player, Activity& state )
    {
      if( state.loaded || !player.getCharacterId() )
        return;
      std::ifstream input( recipeLog( player ) );
      uint32_t id;
      while( input >> id )
        state.completed.insert( id );
      state.loaded = true;
    }

    void recordRecipe( const Entity::Player& player, Activity& state, uint32_t id )
    {
      loadRecipes( player, state );
      if( !state.completed.insert( id ).second || !player.getCharacterId() )
        return;
      std::error_code ec;
      std::filesystem::create_directories( std::filesystem::path( recipeLog( player ) ).parent_path(), ec );
      std::ofstream output( recipeLog( player ), std::ios::app );
      if( ec || !( output << id << '\n' ).flush() )
        Logger::error( "Could not save synthesis record for {}", player.getCharacterId() );
    }

    bool atForge( Entity::Player& player )
    {
      auto forge = exd().getRow< Excel::Level >( 4311940 );
      if( !forge || player.getTerritoryTypeId() != forge->data().TerritoryType )
        return false;
      const auto& spot = forge->data();
      return Common::Util::distance( player.getPos(), { spot.TransX, spot.TransY, spot.TransZ } ) <= 8.f;
    }

    void upgradeRelic( Entity::Player& player, uint32_t requested )
    {
      const auto* w = Relic::current( player );
      if( !w || !atForge( player ) )
        return reply( player, "Visit Gerolt on a job that has completed A Relic Reborn." );
      const bool shield = w->job == Common::ClassJob::Paladin &&
        std::find( std::begin( Relic::shields ), std::end( Relic::shields ), requested ) != std::end( Relic::shields );
      const auto* chain = shield ? Relic::shields : w->stages;
      auto equipped = player.getItemAt( Common::GearSet0, shield ? Common::GearSetSlot::OffHand : Common::GearSetSlot::MainHand );
      unsigned stage = 1;
      while( stage < 8 && ( !equipped || equipped->getId() != chain[ stage - 1 ] ) )
        ++stage;
      if( stage == 8 )
        return reply( player, "Equip a relic eligible for enhancement." );
      const auto target = chain[ stage ];
      if( requested != target )
        return reply( player, "Next enhancement: " + name( target ) + " (" + std::to_string( target ) + ")." );
      if( stage > 1 && !player.isQuestCompleted( Relic::unlocks[ stage ] ) )
        return reply( player, "Complete the corresponding Zodiac quest first." );
      if( stage == 3 || stage == 5 || stage == 7 )
        return reply( player, std::string( "With this weapon equipped, clear " ) +
                      ( stage == 3 ? "Amdapor Keep." : stage == 5 ? "Snowcloak." : "Akh Afah Amphitheatre (Hard)." ) );

      if( Relic::owns( player, target ) || !player.canReceiveItems( { { target, 1 } } ) )
        return reply( player, "Check your inventory for the enhancement and make room first." );
      std::map< uint32_t, uint32_t > materials;
      // Keep old stages. A Paladin shield follows the matching sword upgrade.
      if( shield && stage > 1 )
      {
        if( !Relic::owns( player, w->stages[ stage ] ) )
          return reply( player, "Enhance Curtana first." );
      }
      else if( stage == 1 )
        materials[ 6268 ] = shield ? 1 : w->job == Common::ClassJob::Paladin ? 2 : 3;
      else if( stage == 2 )
        for( uint32_t item = 7851; item <= 7862; ++item )
          materials[ item ] = 1;
      else if( stage == 4 )
        materials = { { 7883, 75 }, { 7885, 3 } };
      else if( stage == 6 )
        materials = { { 9506, 1 }, { 9507, 1 }, { 9508, 1 }, { 9509, 1 } };
      else
        return;

      for( const auto& [ item, count ] : materials )
        if( stock( player, item ) < count )
          return reply( player, "Requires " + std::to_string( count ) + " " + name( item ) + "." );
      std::map< uint32_t, uint32_t > spent;
      for( const auto& [ item, count ] : materials )
      {
        if( !player.removeItem( item, count ) )
          break;
        spent[ item ] = count;
      }
      if( spent.size() == materials.size() && player.addItem( target ) )
        return reply( player, "Enhanced to " + name( target ) + "." );
      for( const auto& [ item, count ] : spent )
        player.addItem( item, count );
      reply( player, "Enhancement cancelled." );
    }

    // The local client has no treasure hunt service for the daily map.
    void exchangeMap( Entity::Player& player )
    {
      if( !atForge( player ) || !player.isQuestCompleted( 66676 ) )
        return reply( player, "Visit Gerolt after completing One Man's Trash." );
      if( !stock( player, 7884 ) || !player.canReceiveItems( { { 7883, 5 } } ) || !player.removeItem( 7884, 1 ) )
        return reply( player, "Bring a mysterious map and make room for five pieces of alexandrite." );
      if( player.addItem( 7883, 5 ) )
        return reply( player, "Exchanged a mysterious map for five pieces of alexandrite." );
      player.addItem( 7884 );
      reply( player, "Map exchange cancelled." );
    }

    // Only quote items needed by the current relic work. Require the exact
    // quoted price on a second invocation before charging any gil.
    void relicSupply( Entity::Player& player, uint32_t item, uint32_t quote )
    {
      if( !atForge( player ) )
        return reply( player, "Visit Gerolt at Hyrstmill." );
      uint32_t price = 0;
      for( const auto& w : Relic::weapons )
      {
        auto quest = player.getQuest( w.quest );
        if( !quest )
          continue;
        if( quest->getSeq() == 3 )
        {
          if( item == w.materiaItem || item == 5601 )
            price = 1000;
          for( const auto& [ key, recipe ] : catalogue() )
            if( recipe.relic && recipe.product == w.precursor && recipe.materials.count( item ) )
              price = item <= 19 ? 100 : 2000;
        }
        if( quest->getSeq() == 255 && item == 6267 )
          price = 5000;
      }
      if( item == 6268 && Relic::current( player ) )
        price = 2000;
      if( item == 7885 && ( player.hasQuest( 66998 ) || player.isQuestCompleted( 66998 ) ) )
        price = 3000;
      if( player.isQuestCompleted( 65892 ) )
      {
        if( item == 9538 || item == 9539 || item == 9540 || ( item >= 9542 && item <= 9544 ) )
          price = 10000;
        for( const auto& [ key, recipe ] : catalogue() )
          if( recipe.relic && recipe.product >= 9510 && recipe.product <= 9517 && recipe.materials.count( item ) )
            price = item <= 19 ? 100 : 2500;
      }
      if( !price )
        return reply( player, "Gerolt has no such supply for your current stage." );
      if( quote != price )
        return reply( player, name( item ) + " costs " + std::to_string( price ) + " gil. Buy one with !relicbuy " +
                      std::to_string( item ) + " " + std::to_string( price ) + "." );
      if( player.getCurrency( Common::CurrencyType::Gil ) < price || !player.canReceiveItems( { { item, 1 } } ) ||
          !player.addItem( item ) )
        return reply( player, "Check your inventory space and gil." );
      player.removeCurrency( Common::CurrencyType::Gil, price );
      reply( player, "Bought " + name( item ) + "." );
    }

    void supply( Entity::Player& player, Activity& state, uint32_t item, uint64_t now )
    {
      auto quest = player.getQuest( 67105 );
      auto marker = exd().getRow< Excel::Level >( 4753815 );
      if( !quest || quest->getSeq() != 1 || !marker || player.getTerritoryTypeId() != marker->data().TerritoryType )
        return reply( player, "Take Deliverance to the Ehcatl Nine foreman first." );
      const auto& spot = marker->data();
      if( Common::Util::distance( player.getPos(), { spot.TransX, spot.TransY, spot.TransZ } ) > 8.f )
        return reply( player, "Move closer to the Ehcatl Nine foreman." );

      loadRecipes( player, state );
      for( const auto& [ id, recipe ] : catalogue() )
      {
        if( recipe.special || recipe.relic || recipe.product != item || !state.completed.count( id ) )
          continue;
        if( !stock( player, item ) || !player.removeItem( item, 1 ) )
          return reply( player, "You need a normal-quality " + name( item ) + "." );
        // Offline quota. One explicit donation earns at least ten points.
        const auto points = std::min( 100, quest->getUI8A() + std::max( 10, recipe.level ) );
        quest->setUI8A( static_cast< uint8_t >( points ) );
        if( points == 100 )
          quest->setSeq( 255 );
        player.updateQuest( *quest );
        state.ready = now + 1000;
        return reply( player, "Delivered " + name( item ) + ". Quota " + std::to_string( points ) + "/100." );
      }
      reply( player, "Use !supply <item ID> to donate one normal-quality item from a recipe you have crafted." );
    }

    bool quickSynthesisUnlocked( const Entity::Player& player )
    {
      for( int job = static_cast< int >( Common::ClassJob::Carpenter ); job <= static_cast< int >( Common::ClassJob::Culinarian ); ++job )
        if( player.getLevelForClass( static_cast< Common::ClassJob >( job ) ) >= 10 )
          return true;
      return false;
    }

    enum class SynthesisEvent : uint32_t
    {
      ResultEffect = 15,
      ItemCreated = 18,
      HighQualityItemCreated = 19
    };

    void sendSynthesisResult( Entity::Player& player, const Recipe& recipe )
    {
      using Network::ActorControl::SetLiveEvent;
      using Network::Util::Packet::sendActorControl;

      constexpr uint32_t HqItemOffset = 1000000;
      const auto recipients = player.getInRangePlayerIds( true );
      const auto event = recipe.hq ? SynthesisEvent::HighQualityItemCreated : SynthesisEvent::ItemCreated;
      const auto item = recipe.product + ( recipe.hq ? HqItemOffset : 0u );
      sendActorControl( recipients, player.getId(), SetLiveEvent, static_cast< uint32_t >( SynthesisEvent::ResultEffect ) );
      sendActorControl( recipients, player.getId(), SetLiveEvent, static_cast< uint32_t >( event ), item, recipe.quantity );
    }

    void craft( Entity::Player& player, Activity& state, uint32_t id, uint64_t now, uint32_t page )
    {
      std::map< uint32_t, uint32_t > recipes;
      for( const auto& [ key, recipe ] : catalogue() )
      {
        const auto& [ job, level, product, quantity, quick, special, relic, hq, materials ] = recipe;
        if( ( id && id != key ) || static_cast< int >( player.getClass() ) != job || level > player.getLevel() )
          continue;
        if( !id )
        {
          recipes.emplace( key, product );
          continue;
        }

        if( special )
        {
          const auto* pIxal = Ixal::recipe( product );
          if( !pIxal || !Ixal::canCraft( player, *pIxal ) )
            return reply( player, "You cannot synthesize this Ixali recipe right now." );
        }

        auto pProduct = exd().getRow< Excel::Item >( product );
        if( !pProduct || quantity > pProduct->data().StackMax ||
            !player.canReceiveItems( { { product, quantity } } ) )
          return reply( player, "Make room for the result first." );
        for( const auto& [ material, count ] : materials )
          if( stock( player, material ) < count )
            return reply( player, "Requires " + std::to_string( count ) + " " + name( material ) + " (normal quality)." );

        std::map< uint32_t, uint32_t > spent;
        for( const auto& [ material, count ] : materials )
        {
          if( !player.removeItem( material, count ) )
            break;
          spent[ material ] = count;
        }
        if( spent.size() != materials.size() || !player.addItem( product, quantity, hq ) )
        {
          for( const auto& [ material, count ] : spent )
            player.addItem( material, count );
          return reply( player, "Synthesis cancelled." );
        }
        // A quick synthesis tick has a separate result sequence.
        if( !state.remaining )
        {
          sendSynthesisResult( player, recipe );
        }
        recordRecipe( player, state, id );
        player.gainSpiritbond( Spiritbond::Activity::Craft, pProduct->data().Level );
        state.ready = now + 3000;
        Common::Service< Manager::PlayerMgr >::ref().onGainExp( player,
          OfflineRules::scale( level * 45, OfflineRules::get().craftingExp ), Manager::PlayerMgr::ExpSource::Trade );
        return;
      }
      if( id || recipes.empty() )
        return reply( player, "No matching recipe for your current class and level." );

      constexpr size_t pageSize = 4;
      const auto pages = ( recipes.size() + pageSize - 1 ) / pageSize;
      page = std::clamp< uint32_t >( page, 1, static_cast< uint32_t >( pages ) );
      auto it = std::next( recipes.begin(), ( page - 1 ) * pageSize );
      std::string options = "Recipes " + std::to_string( page ) + "/" + std::to_string( pages ) +
                            ". Use !recipes <page> or !craft <recipe>.";
      for( size_t i = 0; i < pageSize && it != recipes.end(); ++i, ++it )
        options += " " + std::to_string( it->first ) + " " + name( it->second );
      reply( player, options );
    }

    void refresh( Entity::Player& player )
    {
      player.calculateStats();
      player.sendGearInventory();
      Network::Util::Packet::sendBaseParams( player );
      Network::Util::Packet::sendHudParam( player );
    }

    constexpr uint32_t fullCondition = 30000;

    uint32_t menderPrice( const Excel::Item& item, uint16_t durability )
    {
      // The 3.3 client rounds each piece up before summing the quote.
      constexpr uint32_t prices[]{ 10, 30, 60, 120, 200, 300 };
      const auto band = std::min< size_t >( item.EquipLevel ? ( item.EquipLevel - 1 ) / 10 : 0, std::size( prices ) - 1 );
      return ( prices[ band ] * ( fullCondition - durability ) + fullCondition - 1 ) / fullCondition;
    }

    bool hasCraftLevel( const Entity::Player& player, const Excel::Item& item, uint8_t allowance )
    {
      if( item.Repair < static_cast< uint8_t >( Common::ClassJob::Carpenter ) ||
          item.Repair > static_cast< uint8_t >( Common::ClassJob::Culinarian ) )
        return false;

      const auto level = player.getLevelForClass( static_cast< Common::ClassJob >( item.Repair ) );
      return level && level + allowance >= item.EquipLevel;
    }

    bool useDarkMatter( Entity::Player& player, const Excel::Item& item )
    {
      if( !hasCraftLevel( player, item, 10 ) )
        return false;
      constexpr int32_t grades[]{ 5594, 5595, 5596, 5597, 5598, 10386 };
      auto it = std::find( std::begin( grades ), std::end( grades ), item.RepairItem );
      for( ; it != std::end( grades ); ++it )
        if( stock( player, *it ) && player.removeItem( *it, 1 ) )
          return true;
      return false;
    }

    void repair( Entity::Player& player, bool confirm, bool self = false, uint32_t selected = Common::SoulCrystal )
    {
      uint32_t cost = 0;
      std::vector< ItemPtr > pieces;
      for( uint16_t slot = 0; slot < Common::SoulCrystal; ++slot )
      {
        auto pPiece = player.getItemAt( Common::GearSet0, slot );
        if( ( selected != Common::SoulCrystal && selected != slot ) || !pPiece || pPiece->getDurability() >= fullCondition )
          continue;
        const auto pItem = exd().getRow< Excel::Item >( pPiece->getId() );
        if( !pItem || !pItem->data().RepairItem || !pItem->data().Repair || !pItem->data().Slot )
          continue;
        if( self && ( !confirm || !useDarkMatter( player, pItem->data() ) ) )
          continue;
        pieces.push_back( pPiece );
        cost += menderPrice( pItem->data(), pPiece->getDurability() );
      }
      if( !cost )
        return reply( player, self ? "No damaged equipment can be repaired with your skills and dark matter." :
                                     "All equipped gear is in good condition." );
      if( !confirm )
        return reply( player, "Repair all equipped gear for " + std::to_string( cost ) + " gil with !repair all." );
      if( !self )
      {
        if( player.getCurrency( Common::CurrencyType::Gil ) < cost )
          return reply( player, "Insufficient gil for repairs." );
        player.removeCurrency( Common::CurrencyType::Gil, cost );
      }
      for( auto& pPiece : pieces )
      {
        pPiece->setDurability( static_cast< uint16_t >( fullCondition + ( self ? pPiece->getDurability() : 0 ) ) );
        player.writeItem( pPiece );
      }
      refresh( player );
    }

    void meld( Entity::Player& player, uint32_t slot, uint32_t material )
    {
      auto pGear = slot < Common::SoulCrystal ? player.getItemAt( Common::GearSet0, slot ) : nullptr;
      if( !pGear || !material || !stock( player, material ) )
        return reply( player, "Use !meld <equipped slot 0-12> <materia item ID> with materia from your bags." );
      auto pRow = exd().getRow< Excel::Item >( pGear->getId() );
      if( !pRow || !pRow->data().MateriaSocket || pRow->data().EquipPvPRank )
        return reply( player, "This item cannot be melded here." );
      if( !player.hasReward( Common::UnlockEntry::MateriaMelding ) )
        return reply( player, "Complete Waking the Spirit to unlock materia melding." );
      if( !hasCraftLevel( player, pRow->data(), 0 ) )
        return reply( player, "The corresponding crafting class must reach the equipment level." );

      auto& sockets = pGear->materia;
      const auto count = std::min< size_t >( sockets.size(), pRow->data().MateriaSocket );
      auto end = sockets.begin() + count;
      auto socket = std::find_if( sockets.begin(), end, []( const auto& value ) { return !value.type; } );
      if( socket == end )
        return reply( player, "No free materia sockets." );
      static const auto materia = exd().getRows< Excel::Materia >();
      for( const auto& [ type, pMateria ] : materia )
      {
        if( !type || !pMateria || !pMateria->data().Param )
          continue;
        for( uint8_t grade = 0; grade < 5; ++grade )
        {
          if( pMateria->data().Item[ grade ] != material || pMateria->data().ParamValue[ grade ] <= 0 )
            continue;
          constexpr uint16_t minimumLevel[] = { 15, 30, 45, 55, 160 };
          if( pGear->getItemLevel() < minimumLevel[ grade ] )
            return reply( player, "The equipment level is too low for this materia." );
          // Before Stormblood a higher grade of carbonized matter could substitute.
          constexpr uint32_t catalysts[]{ 5599, 5600, 5601, 5602, 5603 };
          auto catalyst = std::find_if( std::begin( catalysts ) + grade, std::end( catalysts ), [ & ]( uint32_t id ) {
            return stock( player, id ) != 0;
          } );
          if( catalyst == std::end( catalysts ) )
            return reply( player, "Requires grade " + std::to_string( grade + 1 ) + " or higher carbonized matter." );
          if( !player.removeItem( *catalyst, 1 ) )
            return;
          if( !player.removeItem( material, 1 ) )
          {
            player.addItem( *catalyst, 1 );
            return;
          }
          *socket = { static_cast< uint16_t >( type ), grade };
          player.writeItem( pGear );
          refresh( player );
          Common::Service< WorldServer >::ref().playerEvents().materiaMelded.publish( { player, pGear->getId(), material } );
          return;
        }
      }
      reply( player, "That item is not usable materia." );
    }
  }

  namespace
  {
    bool canWork( Entity::Player& player )
    {
      return player.isLoadingComplete() && player.isAlive() && !player.isInCombat() && !player.isOccupiedByEvent() &&
             !player.hasAction() && !player.hasCondition( Common::PlayerCondition::BoundByDuty ) &&
             !player.hasStatusEffectByFlag( Common::StatusEffectFlag::LockActions );
    }

    bool hasTool( Entity::Player& player )
    {
      auto pTool = player.getEquippedWeapon();
      return pTool && pTool->getDurability();
    }
  }

  uint32_t relicRecipe( Common::ClassJob job, uint32_t product )
  {
    for( const auto& [ id, recipe ] : catalogue() )
      if( recipe.relic && recipe.job == static_cast< int >( job ) && recipe.product == product )
        return id;
    return 0;
  }

  uint32_t ixalRecipe( Common::ClassJob job, uint32_t product )
  {
    for( const auto& [ id, recipe ] : catalogue() )
      if( recipe.special && recipe.job == static_cast< int >( job ) && recipe.product == product )
        return id;
    return 0;
  }

  void startCraft( Entity::Player& player, uint32_t mode, uint32_t recipe, uint32_t count, uint64_t now )
  {
    if( !Common::isOfflineSession() || mode == 4 )
      return;

    // Command 700 uses 0/1 for manual/batch synthesis and 2/3 for the
    // corresponding special modes. Do not treat a special order as a normal recipe.
    if( mode > 1 || !recipe || recipe > UINT16_MAX || ( mode ? !count || count > 99 : count != 0 ) )
      return reply( player, "Invalid or unsupported synthesis request." );

    if( !now )
      now = Common::Util::getTimeMs();
    auto& state = activities[ player.getId() ];
    if( state.remaining || now < state.ready || !canWork( player ) || !hasTool( player ) )
      return reply( player, "You cannot synthesize right now." );
    auto it = catalogue().find( recipe );
    if( it != catalogue().end() && it->second.special )
    {
      const auto* pIxal = Ixal::recipe( it->second.product );
      if( !pIxal || !Ixal::canCraft( player, *pIxal ) )
        return reply( player, "You cannot synthesize this Ixali recipe right now." );
    }

    if( !mode )
      return craft( player, state, recipe, now, 1 );

    loadRecipes( player, state );
    if( it == catalogue().end() || !it->second.quick || !quickSynthesisUnlocked( player ) ||
        !state.completed.count( recipe ) || static_cast< int >( player.getClass() ) != it->second.job ||
        player.getLevel() < it->second.level )
      return reply( player, "Quick synthesis requires a level 10 crafter and a previously completed eligible recipe." );

    state.recipe = recipe;
    state.remaining = count;
    state.territory = player.getTerritoryId();
    state.origin = player.getPos();
    state.ready = now + 3000;
  }

  void cancelCraft( Entity::Player& player )
  {
    auto it = activities.find( player.getId() );
    if( it != activities.end() && it->second.remaining )
    {
      it->second.remaining = 0;
      it->second.ready = 0;
    }
  }

  void update( Entity::Player& player, uint64_t now )
  {
    auto it = activities.find( player.getId() );
    if( it == activities.end() || !it->second.remaining )
      return;

    auto& state = it->second;
    if( state.territory != player.getTerritoryId() || Common::Util::distance( state.origin, player.getPos() ) > 0.1f ||
        !canWork( player ) || !hasTool( player ) ||
        static_cast< int >( player.getClass() ) != catalogue().at( state.recipe ).job )
      return cancelCraft( player );

    if( now < state.ready )
      return;

    // Consume only one set of materials per tick. Recheck room and stock even
    // when the client sent a valid batch count before an inventory change.
    craft( player, state, state.recipe, now, 1 );
    if( state.ready <= now )
      return cancelCraft( player );
    if( !--state.remaining )
      reply( player, "Quick synthesis complete." );
  }

  void repairEquipment( Entity::Player& player, bool self, uint32_t storage, uint32_t slot, uint32_t item )
  {
    if( !Common::isOfflineSession() || storage != Common::GearSet0 || !player.isLoadingComplete() ||
        !player.isAlive() || player.isInCombat() || player.hasAction() )
      return;

    constexpr uint32_t menderEvent = 0xB0013;
    if( self ? player.isOccupiedByEvent() : !player.getEvent( menderEvent ) )
      return;
    if( slot != UINT32_MAX )
    {
      if( slot >= Common::SoulCrystal )
        return;
      auto pItem = player.getItemAt( Common::GearSet0, static_cast< uint16_t >( slot ) );
      if( !pItem || pItem->getId() + ( pItem->isHq() ? 1000000u : 0u ) != item )
        return;
    }
    repair( player, true, self, slot == UINT32_MAX ? static_cast< uint32_t >( Common::SoulCrystal ) : slot );
    Network::Util::Packet::sendActorControlSelf( player, player.getId(), Network::ActorControl::UpdateRepairUI );
  }

  void openGatheringLog( Entity::Player& player )
  {
    if( !Common::isOfflineSession() ||
        ( player.getClass() != Common::ClassJob::Miner && player.getClass() != Common::ClassJob::Botanist ) )
      return;

    const auto now = Common::Util::getTimeMs();
    auto& state = activities[ player.getId() ];
    if( state.remaining || now < state.nextHint || now < state.ready || !canWork( player ) || !hasTool( player ) )
      return;

    state.nextHint = now + 10000;
    gather( player, state, 0, now );
  }

  bool handleCommand( Entity::Player& player, const std::string& message )
  {
    if( !Common::isOfflineSession() || message.empty() || message.front() != '!' )
      return false;
    std::istringstream input( message );
    std::string command;
    input >> command;
    if( command == "!cancelcraft" )
    {
      cancelCraft( player );
      return true;
    }
    if( command != "!gather" && command != "!ixal" && command != "!reliccraft" && command != "!craft" &&
        command != "!recipes" && command != "!repair" && command != "!supply" && command != "!meld" &&
        command != "!company" && command != "!relicmap" && command != "!relicupgrade" && command != "!relicbuy" )
      return false;
    const auto now = Common::Util::getTimeMs();
    auto& state = activities[ player.getId() ];
    if( state.remaining || now < state.ready || !canWork( player ) )
    {
      reply( player, "You cannot do that right now." );
      return true;
    }
    if( command == "!relicmap" )
    {
      std::string extra;
      if( input >> extra )
        reply( player, "Use !relicmap at Gerolt to exchange one mysterious map." );
      else
        exchangeMap( player );
      return true;
    }
    if( command == "!company" )
    {
      std::string option;
      input >> option;
      company( player, option );
      return true;
    }
    if( command == "!repair" )
    {
      std::string mode;
      input >> mode;
      repair( player, mode == "all" || mode == "self", mode == "self" );
      return true;
    }
    uint32_t id = 0;
    input >> id;
    if( command == "!relicupgrade" || command == "!relicbuy" )
    {
      uint32_t quote = 0;
      std::string extra;
      const bool validItem = input && id;
      if( validItem && !input.eof() )
        input >> std::ws;
      if( !validItem || ( command == "!relicbuy" && !input.eof() && !( input >> quote ) ) || input >> extra )
        reply( player, "Use !relicupgrade <target ID> or !relicbuy <item ID> [gil price]." );
      else if( command == "!relicupgrade" )
        upgradeRelic( player, id );
      else
        relicSupply( player, id, quote );
    }
    else if( command == "!supply" || command == "!ixal" )
    {
      std::string extra;
      if( !input || !id || input >> extra )
        reply( player, command == "!supply" ? "Use !supply <item ID>." : "Use !ixal <component ID>." );
      else if( command == "!supply" )
        supply( player, state, id, now );
      else if( auto recipe = ixalRecipe( player.getClass(), id ) )
        startCraft( player, 0, recipe, 0, now );
      else
        reply( player, "No Ixal recipe for this component and class." );
    }
    else if( command == "!reliccraft" )
    {
      std::string extra;
      if( !input || !id || input >> extra )
        reply( player, "Use !reliccraft <product ID>." );
      else if( auto recipe = relicRecipe( player.getClass(), id ) )
        startCraft( player, 0, recipe, 0, now );
      else
        reply( player, "No relic recipe for this product and class." );
    }
    else if( command == "!meld" )
    {
      uint32_t item = 0;
      input >> item;
      meld( player, id, item );
    }
    else if( !hasTool( player ) )
      reply( player, "Equip a working tool first." );
    else if( command == "!gather" )
      gather( player, state, id, now );
    else if( player.getClass() >= Common::ClassJob::Carpenter && player.getClass() <= Common::ClassJob::Culinarian )
    {
      uint32_t count;
      if( command == "!craft" && input >> count )
        startCraft( player, 1, id, count, now );
      else
        craft( player, state, command == "!recipes" ? 0 : id, now, command == "!recipes" ? id : 1 );
    }
    else
      reply( player, "Switch to a crafting class first." );
    return true;
  }

  void wear( Entity::Player& player )
  {
    // The standalone Palace floor uses a temporary encounter with no gear cost.
    if( !Common::isOfflineSession() || !player.isConnected() || player.getTerritoryTypeId() == 561 )
      return;
    bool changed = false;
    const auto wearAmount = World::FcBonuses::reduce( 300, World::FcBonuses::value( player, World::FcBonuses::GearWear ) );
    for( uint16_t slot = 0; slot < Common::SoulCrystal; ++slot )
    {
      auto pPiece = player.getItemAt( Common::GearSet0, slot );
      if( !pPiece || !pPiece->getDurability() )
        continue;
      pPiece->setDurability( pPiece->getDurability() > wearAmount ? pPiece->getDurability() - wearAmount : 0 );
      player.writeItem( pPiece );
      changed = true;
    }
    if( changed )
      refresh( player );
  }

  void logout( Entity::Player& player )
  {
    activities.erase( player.getId() );
  }
}
