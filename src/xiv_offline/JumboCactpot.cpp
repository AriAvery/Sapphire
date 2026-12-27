#include "JumboCactpot.h"
#include "OfflineMode.h"
#include "FreeCompany/FcBonuses.h"

#include <Actor/Player.h>
#include <Actor/EventObject.h>
#include "Manager/EventMgr.h"
#include <Util/Util.h>
#include <Util/UtilMath.h>
#include "Network/PacketWrappers/ActorControlSelfPacket.h"
#include <Network/CommonActorControl.h>
#include "WorldServer.h"
#include <Network/Util/PacketUtil.h>
#include <mutex>
#include <cstdio>
#include <cstdlib>
#include <unordered_map>
#include <Territory/Territory.h>

#include <algorithm>
#include <ctime>
#include <vector>

namespace Sapphire::World::JumboCactpot
{
  namespace
  {
    std::mutex ticketMutex;
    constexpr uint16_t TerritoryId = 144;
    constexpr uint16_t SetJumboDrawTime = 0x390;
    constexpr uint32_t MgpCap = 9999999;
    static constexpr uint32_t BrokerLayoutId = 4981824;
    static constexpr uint32_t CashierLayoutId = 5420014;
    static constexpr uint32_t QuestId = 66025;

    static const Common::Vector3 BrokerPos{ 122.855f, 12.985f, -9.366f };
    static const Common::Vector3 CashierPos{ 126.421f, 12.955f, -20.249f };

    constexpr uint32_t ReelBaseId = 2005059;
    constexpr uint32_t HousingBaseId = 2005058;

    // Reel candidates are EObj states 3..12 (3 = digit 0, ..., 12 = digit 9).
    // State 2 is the idle face at the draw instant. Digit reels spin through all
    // ten candidates every 200 ms, staggered 40 ms per reel, then lock onto the
    // winning candidate at 5 s per reel once a winner is available. The reel
    // animation (and thus this candidate mapping) is opt-in calibration only via
    // XIV_JUMBO_REELS until verified in game.
    constexpr uint8_t reelState( int64_t elapsedMs, int index, uint32_t winner, bool haveWinner )
    {
      if( elapsedMs < 600 )
        return 2;

      if( haveWinner && elapsedMs >= 5000LL * ( index + 1 ) )
      {
        uint32_t digit = winner;
        for( int j = 0; j < index; ++j )
          digit /= 10;
        return static_cast< uint8_t >( 3 + digit % 10 );
      }

      constexpr int64_t StepMs = 200;
      constexpr int64_t StaggerMs = 40;
      return static_cast< uint8_t >( 3 + ( ( elapsedMs + index * StaggerMs ) / StepMs ) % 10 );
    }

    static_assert( reelState( 0, 0, 0, false ) == 2 ); // T: start face
    static_assert( reelState( 599, 0, 0, false ) == 2 ); // T: pop_anim held through 599 ms
    static_assert( reelState( 4999, 0, 7, true ) == 7 ); // just before the 5 s lock
    static_assert( reelState( 5000, 0, 7, true ) == 10 ); // winner 0007 units digit locks at +5 s
    static_assert( reelState( 20000, 0, 7, true ) == 10 ); // winner 0007, +20 s
    static_assert( reelState( 20000, 1, 7, true ) == 3 );
    static_assert( reelState( 20000, 2, 7, true ) == 3 );
    static_assert( reelState( 20000, 3, 7, true ) == 3 );
    static_assert( reelState( 20000, 0, 9999, true ) == 12 ); // winner 9999, +20 s
    static_assert( reelState( 20000, 1, 9999, true ) == 12 );
    static_assert( reelState( 20000, 2, 9999, true ) == 12 );
    static_assert( reelState( 20000, 3, 9999, true ) == 12 );
    static_assert( reelState( 20000, 0, 7, false ) == 3 ); // retry without a winner keeps spinning
    static_assert( reelState( 20000, 0, 7, false ) != reelState( 20000, 0, 7, true ) );

    constexpr bool reelStateExhaustiveChecks()
    {
      // all 10 digits at all 4 indexes, winner = digit*1111, fully locked at +20 s
      for( uint32_t digit = 0; digit < 10; ++digit )
      {
        for( int index = 0; index < 4; ++index )
        {
          if( reelState( 20000, index, digit * 1111u, true ) != static_cast< uint8_t >( 3 + digit ) )
            return false;
        }
      }

      // asymmetric winner 0129 -> indexes 0..3 lock to states 12, 5, 4, 3
      constexpr uint8_t Expected[]{ 12, 5, 4, 3 };
      for( int index = 0; index < 4; ++index )
      {
        if( reelState( 20000, index, 129u, true ) != Expected[ index ] )
          return false;
      }

      return true;
    }

    static_assert( reelStateExhaustiveChecks() );

    Entity::EventObjectPtr getOrAddReel( ::Sapphire::Territory& zone, int index, uint8_t state )
    {
      const bool housing = index == 4;
      const auto name = housing ? std::string( "jumbo_housing" ) : "jumbo_reel_" + std::to_string( index );
      if( auto obj = zone.getEObjByName( name ) )
        return obj;

      if( housing )
        return zone.addEObj( name, HousingBaseId, 5488485, 5571069, state,
                             { 113.76f, 13.89f, 1.37f }, 1.0f, 0.0f, 0 );

      static const Common::Vector3 reels[]{ { 116.48f, 13.0f, -1.33f },
                                            { 113.98f, 13.0f, -0.84f },
                                            { 111.75f, 13.0f, -0.33f },
                                            { 109.22f, 13.0f, 0.38f } };
      return zone.addEObj( name, ReelBaseId, 5674935 + static_cast< uint32_t >( index ),
                           5674998 + static_cast< uint32_t >( index ), state, reels[ index ], 1.0f, 0.0f, 0 );
    }

    void setReelState( ::Sapphire::Territory& zone, int index, uint8_t state )
    {
      if( index < 0 || index > 4 )
        return;
      auto obj = getOrAddReel( zone, index, state );
      if( obj && obj->getState() != state )
        obj->setState( state );
    }

    void setExistingReelState( ::Sapphire::Territory& zone, int index, uint8_t state )
    {
      const auto name = index == 4 ? std::string( "jumbo_housing" ) : "jumbo_reel_" + std::to_string( index );
      if( zone.getEObjByName( name ) )
        setReelState( zone, index, state );
    }
    void sendChat( Entity::Player& player, const std::string& msg )
    {
      Network::Util::Packet::sendChat( player, Common::ChatType::SystemMessage, msg );
    }

    bool atNpc( Entity::Player& player, uint32_t eventId )
    {
      const Common::Vector3* pos = nullptr;
      if( eventId == BrokerId )
        pos = &BrokerPos;
      else if( eventId == CashierId )
        pos = &CashierPos;
      else
        return false;

      const auto event = player.getEvent( eventId );
      if( !event )
        return false;

      const auto layoutId = static_cast< uint32_t >( event->getActorId() );
      if( eventId == BrokerId && layoutId != BrokerLayoutId )
        return false;
      if( eventId == CashierId && layoutId != CashierLayoutId )
        return false;

      if( !player.isConnected() || !player.isLoadingComplete() || !player.isAlive() || player.isInCombat() ||
          player.hasCondition( Common::PlayerCondition::BetweenAreas ) ||
          player.hasCondition( Common::PlayerCondition::BoundByDuty ) )
        return false;

      if( player.getTerritoryTypeId() != TerritoryId )
        return false;

      if( !player.isQuestCompleted( QuestId ) )
        return false;

      return Common::Util::distance( player.getPos(), *pos ) <= 5.0f;
    }

    // The inaugural drawing on 28 February 2015 is drawing 1.
    uint32_t displayDraw( uint32_t draw )
    {
      constexpr uint32_t first = Ticket::drawAt( 1425150000 );
      return draw < first ? draw : draw - first + 1;
    }

    void broker( Entity::Player& player, Ticket t, uint32_t upcoming )
    {

      // The unlock quest already introduced the game. Open the number picker directly.
      Common::Service< World::WorldServer >::ref().queueForPlayer(
          player.getCharacterId(),
          Network::Packets::WorldPackets::Server::makeActorControlSelf(
              player.getId(), Network::ActorControl::DirectorUpdate, BrokerId, 29, 1, 0, 0, 0 ) );

      std::vector< uint32_t > vals{ t.draw == upcoming,
                                    displayDraw( upcoming ),
                                    t.draw == upcoming ? t.number : 0u,
                                    t.sold,
                                    !history( Ticket::publishedDraw( std::time( nullptr ) ) ).empty(),
                                    0,
                                    0,
                                    0,
                                    0,
                                    0,
                                    0,
                                    0,
                                    0,
                                    0 };
      vals.insert( vals.end(), std::begin( Ticket::Prizes ), std::end( Ticket::Prizes ) );
      Common::Service< Manager::EventMgr >::ref().playScene( player, BrokerId, 9, 0, vals );

      auto pEvent = player.getEvent( BrokerId );
      if( !pEvent )
        return;

      pEvent->setSceneYieldCallback(
          [ upcoming ]( Entity::Player& player, uint8_t request,
                        const std::vector< uint32_t >& args ) -> std::vector< uint32_t >
          {
            if( request != 6 || args.size() != 1 )
              return { 0 };

            if( args[ 0 ] > 9999 )
              return { 0 };

            if( !atNpc( player, BrokerId ) )
              return { 0 };

            std::lock_guard< std::mutex > lock( ticketMutex );

            Ticket t;
            if( !load( player, t, upcoming ) )
              return { 0 };

            if( upcoming != Ticket::nextDraw( std::time( nullptr ) ) )
              return { 0 };

            const auto balance = player.getCurrency( Common::CurrencyType::Mgp );
            if( balance < Ticket::kPrice )
              return { 0 };

            // Winning number is resolved after the draw, not at purchase.
            if( !t.buy( upcoming, args[ 0 ], 0 ) )
              return { 0 };

            if( !save( player, t, balance - Ticket::kPrice ) )
              return { 0 };

            return { 1 };
          } );
    }
    void cashier( Entity::Player& player, Ticket t, uint32_t upcoming, int64_t now )
    {
      auto& mgr = Common::Service< Manager::EventMgr >::ref();
      if( !t.available( upcoming ) )
      {
        std::vector< uint32_t > param;
        if( t.draw == upcoming )
          param = { 112, static_cast< uint32_t >( Ticket::drawTime( upcoming ) ) };
        else if( t.draw && t.draw < upcoming - 1 && t.draw > t.claimedDraw )
          param = { 104 };
        else
          param = { 111 };
        mgr.playScene( player, CashierId, 0, 0, param );
        return;
      }

      if( Ticket::publishedDraw( now ) < upcoming - 1 )
      {
        sendChat( player, "The Jumbo Cactpot drawing is in progress. Please wait for the final digit." );
        return;
      }

      const bool current = ( t.draw == upcoming - 1 );

      // Resolve the winning number for the elapsed drawing before claiming.
      uint32_t winner = 0;
      if( !getWinner( upcoming - 1, winner ) )
      {
        sendChat( player, "The Jumbo Cactpot results are unavailable. Please try again." );
        return;
      }
      if( current )
        t.winning = winner;
      else
        t.previousWinning = winner;

      const auto number = current ? t.number : t.previousNumber;
      const auto winning = current ? t.winning : t.previousWinning;

      uint32_t matched = 0;
      if( !t.claim( upcoming, matched ) )
        return;

      const bool early = Ticket::firstHour( now, upcoming - 1 );
      uint32_t added = Ticket::Prizes[ Ticket::rank( matched ) ];
      if( early )
        added += added / 10;
      added = FcBonuses::increase( added, FcBonuses::value( player, FcBonuses::Family::Mgp ) );

      const auto balance = player.getCurrency( Common::CurrencyType::Mgp );
      added = balance >= MgpCap ? 0u : std::min( added, MgpCap - balance );
      if( !save( player, t, balance + added ) )
        return;

      const auto rank = Ticket::rank( matched );
      Common::Service< World::WorldServer >::ref().queueForPlayer(
          player.getCharacterId(),
          Network::Packets::WorldPackets::Server::makeActorControlSelf(
              player.getId(), Network::ActorControl::DirectorUpdate, CashierId, 27, rank, added, 0, early ) );

      std::vector< uint32_t > params{
          displayDraw( upcoming - 1 ), number, winning, rank, early, 0, t.sold, 0, 1, 0, 0, 0, 0, 0, 0, 0 };
      params.insert( params.end(), std::begin( Ticket::Prizes ), std::end( Ticket::Prizes ) );
      mgr.playScene( player, CashierId, 10, 0, params );
    }
  }
  struct FFXIVIpcJumboCactpotHistory : public Network::Packets::FFXIVIpcBasePacket< 0x034A >
  {
    struct Entry
    {
      uint32_t timeUnix;
      uint16_t drawingNumber;
      uint16_t winningNumber;
      uint32_t mgp;
      uint32_t itemId; // always 0
      char name[ 32 ]; // NUL-terminated
    } entries[ 20 ];
  };

  static_assert( sizeof( FFXIVIpcJumboCactpotHistory::Entry ) == 48 );
  static_assert( sizeof( FFXIVIpcJumboCactpotHistory ) == 20 * 48 );

  bool tryHistory( Entity::Player& player, uint32_t eventId, uint32_t order )
  {
    if( eventId != BrokerId || order != 6 || !Common::isOfflineSession() )
      return false;
    if( !atNpc( player, BrokerId ) )
      return true;
    const auto elapsed = Ticket::publishedDraw( std::time( nullptr ) );
    const auto packet = Network::Packets::makeZonePacket< FFXIVIpcJumboCactpotHistory >( player.getId() );
    auto& data = packet->data();

    data = {};
    const auto rows = history( elapsed );
    size_t index = 0;
    for( const auto& winner : rows )
    {
      if( index >= 20 )
        break;
      auto& entry = data.entries[ index++ ];
      entry.timeUnix = static_cast< uint32_t >( Ticket::drawTime( winner.draw ) );
      entry.drawingNumber = static_cast< uint16_t >( displayDraw( winner.draw ) );
      entry.winningNumber = static_cast< uint16_t >( winner.winning );
      entry.mgp = Ticket::Prizes[ 0 ];
      winner.name.copy( entry.name, sizeof( entry.name ) - 1 );
    }

    Common::Service< World::WorldServer >::ref().queueForPlayer( player.getCharacterId(), packet );
    return true;
  }

  static std::string announcement( uint32_t drawing, uint32_t winner, int stage )
  {
    std::string message;
    std::string drawingTag = "drawing #" + std::to_string( drawing );

    switch( stage )
    {
    case 1:
      message = "The Jumbo Cactpot " + drawingTag + " begins in one minute! Get your tickets now!";
      break;

    case 2:
      message = "The Jumbo Cactpot " + drawingTag + " begins in ten seconds!";
      break;

    case 3:
      message = "The Jumbo Cactpot " + drawingTag + " begins! Watch for the winning digits.";
      break;

    case 4:
    case 5:
    case 6:
    case 7:
      message = "The Jumbo Cactpot " + drawingTag + "   " + Ticket::formatNumber( winner, stage );
      break;

    case 8:
      message = "The Jumbo Cactpot " + drawingTag + "   " + Ticket::formatNumber( winner, stage ) +
                " wins! Visit the cashier for the early bird bonus.";
      break;
    }

    return message;
  }

  void updateCeremony( ::Sapphire::Territory& zone, int64_t now )
  {
    if( !Common::isOfflineSession() || zone.getTerritoryTypeId() != TerritoryId )
      return;

    static const bool reelsOn = []() { const auto v = std::getenv( "XIV_JUMBO_REELS" ); return v && std::string( v ) == "1"; }();
    static bool reelsActive = false;
    static int64_t reelsEnd = 0;
    if( reelsOn && reelsActive && now >= reelsEnd )
    {
      const bool closing = now == reelsEnd;
      setExistingReelState( zone, 4, closing ? 2 : 1 );
      for( int i = 0; i < 4; ++i )
        setExistingReelState( zone, i, closing ? 14 : 1 );
      if( !closing )
        reelsActive = false;
    }
    if( zone.getPlayers().empty() )
      return;

    // Include the pre-draw minute when choosing the ceremony, never when resolving a ticket.
    const auto draw = Ticket::drawAt( now + 60 );
    const auto phase = Ticket::phase( Ticket::drawTime( draw ), now );
    if( !phase || !draw )
      return;

    static uint32_t drawId = 0;
    static uint32_t preWarnDraw = 0;
    static uint32_t winningNumber = 0;
    static int64_t nextAttempt = 0;
    static bool haveWinner = false;
    static std::unordered_map< uint64_t, int > charPhase;
    if( drawId != draw )
    {
      drawId = draw;
      preWarnDraw = 0;
      charPhase.clear();
      winningNumber = 0;
      nextAttempt = 0;
      haveWinner = false;
    }

    if( phase >= 3 && !haveWinner && now >= nextAttempt )
    {
      std::lock_guard< std::mutex > lock( ticketMutex );
      if( getWinner( draw, winningNumber ) )
        haveWinner = true;
      else
        nextAttempt = now + 1;
    }

    if( reelsOn )
    {
      const auto start = Ticket::drawTime( draw );
      const auto rel = now - start;
      if( rel < 0 )
      {
        // Only resolve existing reel EObjs once per drawing during the pre-warning minute.
        if( preWarnDraw != draw )
        {
          preWarnDraw = draw;
          for( int i = 0; i <= 4; ++i )
            setReelState( zone, i, 1 );
        }
      }
      else
      {
        reelsActive = true;
        reelsEnd = start + 30;
        setReelState( zone, 4, rel == 0 ? 4 : 3 );
        const auto elapsedMs = rel * 1000 + static_cast< int64_t >( Common::Util::getTimeMs() % 1000 );
        for( int i = 0; i < 4; ++i )
          setReelState( zone, i, reelState( elapsedMs, i, winningNumber, haveWinner ) );
      }
    }
    if( phase >= 3 && !haveWinner )
      return;

    for( const auto& [ id, pPlayer ] : zone.getPlayers() )
    {
      if( !pPlayer || !pPlayer->isConnected() || !pPlayer->isLoadingComplete() ||
          pPlayer->getTerritoryTypeId() != TerritoryId )
        continue;

      auto& last = charPhase[ pPlayer->getCharacterId() ];
      if( last >= phase )
        continue;
      last = phase;
      const auto msg = announcement( displayDraw( draw ), winningNumber, phase );
      auto packet =
          Network::Packets::makeZonePacket< Network::Packets::WorldPackets::Server::FFXIVIpcSendSystemMessage >(
              pPlayer->getId() );
      packet->data().MessageParam = 5;
      std::snprintf( packet->data().Message, sizeof( packet->data().Message ), "%s", msg.c_str() );
      Common::Service< World::WorldServer >::ref().queueForPlayer( pPlayer->getCharacterId(), packet );
    }
  }

  void pollWeekly( int64_t now )
  {
    if( !Common::isOfflineSession() )
      return;

    // World update runs on one thread. Catch up after a sleeping world resumes.
    static uint32_t lastPolledDraw = 0;
    static int64_t retryAfter = 0;
    const auto elapsed = Ticket::drawAt( now );
    if( !elapsed || elapsed == lastPolledDraw || now < retryAfter )
      return;
    std::lock_guard< std::mutex > lock( ticketMutex );
    uint32_t winner = 0;
    if( getWinner( elapsed, winner ) )
      lastPolledDraw = elapsed;
    else
      retryAfter = now + 60;
  }

  bool tryTalk( Entity::Player& player, uint64_t actorId, uint32_t eventId )
  {
    if( !Common::isOfflineSession() )
      return false;

    if( player.getTerritoryTypeId() != TerritoryId )
      return false;

    const auto layoutId = static_cast< uint32_t >( actorId );

    if( ( eventId != BrokerId && eventId != CashierId ) || ( eventId == BrokerId && layoutId != BrokerLayoutId ) ||
        ( eventId == CashierId && layoutId != CashierLayoutId ) )
      return false;

    if( !atNpc( player, eventId ) )
      return true;
    std::lock_guard< std::mutex > lock( ticketMutex );

    const auto now = std::time( nullptr );
    const auto upcoming = Ticket::nextDraw( now );

    // Gold Saucer global time: 0x390 param1 drives the payout/purchase clock.
    // Send the next draw time before the scene so both dialogs share it.
    Common::Service< World::WorldServer >::ref().queueForPlayer(
        player.getCharacterId(),
        Network::Packets::WorldPackets::Server::makeActorControlSelf(
            player.getId(), SetJumboDrawTime, static_cast< uint32_t >( Ticket::drawTime( upcoming ) ) ) );

    Ticket ticket;
    if( !load( player, ticket, eventId == BrokerId ? upcoming : upcoming - 1 ) )
    {
      sendChat( player, "An error occurred while retrieving your Jumbo Cactpot ticket." );
      return true;
    }

    if( eventId == BrokerId )
      broker( player, ticket, upcoming );
    else
      cashier( player, ticket, upcoming, now );

    return true;
  }
}
