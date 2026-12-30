#pragma once
#include "Manager/FreeCompanyMgr.h"
#include "FreeCompany/FcActions.h"
#include "FreeCompany/FcBonuses.h"
#include "xiv_offline/Spiritbond.h"
#include "xiv_offline/Frontline.h"
#include "xiv_offline/Cactpot.h"
#include "xiv_offline/JumboCactpot.h"
#include "Network/PacketWrappers/CompanyProfilePacket.h"
#include "xiv_offline/FcSocialProfile.h"
#include "xiv_offline/FcActivityHistory.h"
#include <cstdint>
#include <ctime>
#include <Database/DatabaseDef.h>
#include <sstream>

namespace Sapphire::World::AdventurerLife
{
  bool testJumboCactpotPollWeekly()
  {
    using namespace Sapphire::World::JumboCactpot;
    bool ok = true;
    auto expect = [ & ]( bool cond ) { ok = ok && cond; };

    auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();

    // Exercise the current elapsed draw in the isolated test database.
    const auto testDraw = Ticket::drawAt( std::time( nullptr ) );

    auto readWinning = [ & ]( uint32_t& out ) -> bool
    {
      auto row = db.queryOne( Db::JUMBO_RESULT, testDraw );
      if( !row )
        return false;
      out = row->get< uint32_t >( Mysql::Column( 1 ) );
      return true;
    };

    uint32_t winning = 0;
    const int64_t now = Ticket::drawTime( testDraw );
    expect( now > 0 );
    expect( Ticket::drawAt( now ) == testDraw );

    pollWeekly( now );

    // First poll must have created the row with a valid winning number.
    expect( readWinning( winning ) );
    expect( winning <= 9999 );

    // Second poll must leave the winning number stable.
    pollWeekly( now );
    uint32_t winningAgain = 0;
    expect( readWinning( winningAgain ) );
    expect( winningAgain == winning );

    // A second resolver must reuse the persisted drawing.
    expect( getWinner( testDraw, winningAgain ) && winningAgain == winning );
    return ok;
  }

  bool testCompanySocial()
  {
    bool ok = true;
    auto expect = [ & ]( bool cond ) { ok = ok && cond; };

    {
      CompanyHistory h;
      CompanyHistory::Entry e;
      e.id = 0xAABBCCDDEEFF0011ULL;
      e.date = 0x11223344u;
      e.param = 0x55667788u;
      e.type = 0x99AA;
      e.sex = 0xBB;
      e.name = "High Bytes Name";
      e.rank = "Master Of Everything";
      for( int i = 0; i < 201; ++i )
        h.add( e );
      expect( h.entries.size() == CompanyHistory::MaxEntries );
      const auto bytes = h.encode();
      const std::vector< char > encoded( bytes.begin(), bytes.end() );
      CompanyHistory h2;
      if( !h2.decode( encoded ) || h2.entries.empty() )
        return false;
      expect( h2.entries.size() == CompanyHistory::MaxEntries );
      expect( h2.entries.front().id == 0xAABBCCDDEEFF0011ULL );
      expect( h2.entries.front().date == 0x11223344u );
      expect( h2.entries.front().param == 0x55667788u );
      expect( h2.entries.front().type == 0x99AA );
      expect( h2.entries.front().sex == 0xBB );
      expect( h2.entries.front().name == "High Bytes Name" );
      expect( h2.entries.front().rank == "Master Of Everything" );
      auto truncated = encoded;
      truncated.pop_back();
      expect( !h2.decode( truncated ) );
      auto trailing = encoded;
      trailing.push_back( 0 );
      expect( !h2.decode( trailing ) );
    }
    {
      CompanyRanks r;
      expect( r.add( "Member" ) == -1 ); // duplicate name rejected
      expect( r.add( "Recruit" ) == 3 );
      expect( r.add( "Veteran" ) == 4 );
      expect( r.remove( 3 ) ); // sparse delete
      expect( !r.exists( 3 ) );
      expect( r.add( "Recruit" ) == 3 ); // re-add reuses freed slot
      expect( r.remove( 0 ) == false ); // protected removal
      expect( r.remove( 1 ) == false );
      expect( r.remove( 2 ) == false );
      expect( r.remove( 3 ) );
      expect( r.add( "Adept" ) == 3 );
      expect( r.rows[ 3 ].sort == 4 );
      CompanyRanks s;
      std::array< uint8_t, 16 > bad{};
      bad[ 0 ] = 1; bad[ 1 ] = 0; bad[ 2 ] = 2;
      expect( !s.reorder( bad ) ); // master must keep sort 0
      std::array< uint8_t, 16 > good{};
      good[ 0 ] = 0; good[ 1 ] = 2; good[ 2 ] = 1;
      expect( s.reorder( good ) );
      expect( s.rows[ 1 ].sort == 2 && s.rows[ 2 ].sort == 1 );
      r.rows[ 3 ].permissions[ 0 ] = 7; // permission persistence
      auto enc = encodeRanks( r );
      CompanyRanks d;
      expect( decodeRanks( enc, d ) );
      expect( d.rows[ 3 ].permissions[ 0 ] == 7 );
      if( !enc.empty() ) enc.pop_back(); // truncated decode
      CompanyRanks d2;
      expect( !decodeRanks( enc, d2 ) );
      CompanyRanks bad2; // invalid state
      bad2.rows[ 3 ] = CompanyRanks::Rank{ "Ghost", 0, {} };
      expect( !bad2.valid() );
      expect( encodeRanks( bad2 ).empty() );
    }

    {
      Sapphire::FreeCompany company( 1, "Finch", "FC", 42, 0 );
      company.setCredit( 3500 );
      company.setRank( 8 );
      using namespace Sapphire::World::FcActions;

      expect( buy( company, 1, 100, 5, 10 ) );
      expect( company.getCredit() == 3400 );
      expect( !buy( company, 2, 999999, 5, 10 ) ); // insufficient funds
      expect( !buy( company, 2, 100, 9, 10 ) ); // rank requirement not met
      expect( activate( company, 0, 2, 100 ) );
      expect( company.getActiveActionIdArr()[ 0 ] == 1 );
      expect( company.getActiveActionTimeLeftArr()[ 0 ] == 100u + 24u * 3600u );
      expect( !expire( company, 100u + 24u * 3600u - 1 ) ); // expiry boundary: not yet expired
      expect( expire( company, 100u + 24u * 3600u ) ); // expiry boundary: exactly expired
      expect( company.getActiveActionIdArr()[ 0 ] == 0 );
      expect( buy( company, 3, 100, 8, 10 ) );
      expect( discard( company, 0 ) );
      expect( !discard( company, 0 ) );
      expect( buy( company, 4, 100, 8, 10 ) );
      expect( activate( company, 0, 2, 50 ) && cancel( company, 0 ) && !cancel( company, 0 ) );
    }

    {
      Sapphire::FreeCompany company( 1, "Finch", "FC", 42, 0 );
      company.setFcStatus( Common::FreeCompanyStatus::Normal );
      company.getActiveActionIdArr()[ 0 ] = 1;
      company.getActiveActionTimeLeftArr()[ 0 ] = 200;
      namespace sb = Sapphire::World::Spiritbond;

      expect( sb::gain( sb::Activity::Combat, 49, 50, true, 0, 0 ) == 71 );
      expect( sb::gain( sb::Activity::Combat, 49, 34, true, 0, 0 ) == 19 );
      expect( sb::gain( sb::Activity::Combat, 49, 34, true, 0, 0, 4 ) < 19 );
      expect( sb::gain( sb::Activity::Combat, 41, 22, true, 4, 4 ) == 0 );
      expect( sb::gain( sb::Activity::Combat, 1, 50, true, 4, 4 ) == 0 );
      expect( sb::gain( sb::Activity::Craft, 1, 1, false, 0, 0 ) == 85 );
      expect( sb::gain( sb::Activity::Craft, 50, 19, false, 0, 0 ) == 0 );
      expect( sb::gain( sb::Activity::Gather, 49, 50, false, 0, 0 ) == 9 );
      expect( sb::gain( sb::Activity::Gather, 1, 50, false, 0, 0 ) == 9 );
      expect( sb::gain( sb::Activity::Craft, 1, 55, false, 0, 6 ) == 101 );
      expect( sb::gain( sb::Activity::Craft, 50, 19, true, 5, 6 ) == 0 );
      expect( sb::gain( sb::Activity::Combat, 49, 50, true, 2, 0 ) > 71 );
      expect( sb::gain( sb::Activity::Combat, 49, sb::combatLevel( 50, 15, 42 ), false, 0, 0 ) >
              sb::gain( sb::Activity::Combat, 49, sb::combatLevel( 50, 17, 48 ), false, 0, 0 ) );
      expect( sb::gain( sb::Activity::Combat, 49, sb::combatLevel( 50, 50001, 0 ), true, 5, 3 ) == 0 );
      for (int n = 0; n <= 4; ++n) {
        Frontline::Match match;
        match.update(1000, 0, -15, -200);
        int t = 1000;
        for (int i = 0; i < n; ++i) {
          for (int j = 0; j < 6; ++j) {
            t += 1000;
            if (i % 2 == 0)
              match.update(t, 0, -15, -163);
            else
              match.update(t, 148, -15, 86);
          }
        }
        match.update(241000, 0, -15, -200);
        expect(match.done);
        expect(match.rank == (n < 2 ? 0 : 5 - n));
        expect(match.captures == n);
      }

      {
        {
          using Ticket = Sapphire::World::JumboCactpot::Ticket;
          const int64_t dt = 241200;
          constexpr auto t0 = Ticket::kDrawEpoch;
          expect( Ticket::publishedDraw( t0 - 1 ) == 0 );
          expect( Ticket::publishedDraw( t0 + 19 ) == 0 );
          expect( Ticket::publishedDraw( t0 + 20 ) == 0 );
          expect( Ticket::publishedDraw( t0 + Ticket::kWeek + 19 ) == 0 );
          expect( Ticket::publishedDraw( t0 + Ticket::kWeek + 20 ) == 1 );
          expect( Ticket::publishedDraw( t0 + 2 * Ticket::kWeek + 20 ) == 2 );
          expect( Ticket::phase( dt, dt - 61 ) == 0 );
          expect( Ticket::phase( dt, dt - 60 ) == 1 );
          expect( Ticket::phase( dt, dt - 11 ) == 1 );
          expect( Ticket::phase( dt, dt - 10 ) == 2 );
          expect( Ticket::phase( dt, dt - 1 ) == 2 );
          expect( Ticket::phase( dt, dt ) == 3 );
          expect( Ticket::phase( dt, dt + 4 ) == 3 );
          expect( Ticket::phase( dt, dt + 5 ) == 4 );
          expect( Ticket::phase( dt, dt + 10 ) == 5 );
          expect( Ticket::phase( dt, dt + 15 ) == 6 );
          expect( Ticket::phase( dt, dt + 20 ) == 7 );
          expect( Ticket::phase( dt, dt + 25 ) == 8 );
          expect( Ticket::phase( dt, dt + 29 ) == 8 );
          expect( Ticket::phase( dt, dt + 30 ) == 0 );
          expect( Ticket::formatNumber( 1234, 0 ) == "****" );
          expect( Ticket::formatNumber( 1234, 3 ) == "****" );
          expect( Ticket::formatNumber( 1234, 4 ) == "***4" );
          expect( Ticket::formatNumber( 1234, 5 ) == "**34" );
          expect( Ticket::formatNumber( 1234, 6 ) == "*234" );
          expect( Ticket::formatNumber( 1234, 7 ) == "1234" );
          expect( Ticket::formatNumber( 1234, 8 ) == "1234" );
          expect( Ticket::formatNumber( 7, 7 ) == "0007" );
          expect( Ticket::formatNumber( 42, 5 ) == "**42" );
        }
        expect( testJumboCactpotPollWeekly() );
        using Ticket = Sapphire::World::JumboCactpot::Ticket;
        Ticket t{};
        expect( t.valid() );
        expect( Ticket::drawTime( 0 ) == 241200 && ( ( 241200 / 86400 + 4 ) % 7 ) == 6 );
        expect( Ticket::drawAt( 241199 ) == 0 && Ticket::drawAt( 241200 ) == 0 && Ticket::nextDraw( 241200 ) == 1 );
        expect( Ticket::matches( 0, 0 ) == 4 );
        for( uint32_t m = 0; m <= 4; ++m )
          expect( Ticket::rank( m ) == 4u - m );
        expect( Ticket::Prizes[ Ticket::rank( Ticket::matches( 5698, 5798 ) ) ] == 10080 );
        expect( Ticket::matches( 7, 1007 ) == 3 );
        expect( Ticket::matches( 0, 10 ) == 1 );
        uint32_t m = 9;
        expect( t.buy( 1, 1234, 5678 ) && !t.buy( 1, 1111, 2222 ) );
        expect( t.claim( 2, m ) && m == 0 );
        expect( !t.claim( 2, m ) );
        expect( t.buy( 2, 4321, 9876 ) && t.claimedDraw == 1 );
        expect( !t.buy( 2, 9999, 9999 ) );
        expect( !t.available( 4 ) );
        expect( t.claim( 3, m ) && m == Ticket::matches( 4321, 9876 ) && t.claimedDraw == 2 );
        Ticket p{};
        expect( p.buy( 2, 1111, 2222 ) && p.buy( 3, 3333, 4444 ) && p.claim( 3, m ) && m == Ticket::matches( 1111, 2222 ) );
        expect( !Ticket{}.claim( 1, m ) );
        expect( !t.buy( 4, 10000, 1 ) && !t.buy( 4, 1, 10000 ) );
        expect( t.valid() );
        expect( Ticket::firstHour( Ticket::drawTime( 1 ), 1 ) );
        expect( !Ticket::firstHour( Ticket::drawTime( 1 ) + 3600, 1 ) );
        expect( Ticket::nextDraw( Ticket::drawTime( 1 ) - 1 ) == 1 );
        expect( Ticket::nextDraw( Ticket::drawTime( 1 ) ) == 2 );
      }

      {
        using namespace Sapphire::World::Cactpot;

        Ticket t;
        t.day = 3; t.used = 1; t.board = 123456789; t.mask = 0b000000101; // cells 0 and 2 revealed
        expect( Ticket::position( 0, 0 ) == 1 );
        expect( Ticket::position( 2, 2 ) == 9 );
        expect( Ticket::position( 1, 2 ) == 8 );
        expect( Ticket::position( 3, 0 ) == 0 );  // x out of range
        expect( Ticket::position( 0, 3 ) == 0 );  // y out of range
        expect( Ticket::position( 0xFFFFFFFFu, 0 ) == 0 );  // > INT_MAX rejected
        expect( Ticket::position( 0, 0x80000000u ) == 0 );  // > INT_MAX rejected
        expect( t.visible( 0 ) && t.visible( 2 ) );
        expect( !t.visible( 1 ) && !t.visible( 3 ) );
        expect( !t.visible( -1 ) && !t.visible( 9 ) );

        static constexpr int NATIVE[ 8 ] = { 4, 5, 6, 1, 2, 3, 7, 8 };
        for( uint32_t s = 0; s < 8; ++s )
          expect( Ticket::nativeLine( s ) == NATIVE[ s ] );
        expect( Ticket::nativeLine( 8 ) == 0 );

        t.board = 541687932;
        t.mask = 23;
        expect( t.finish( Ticket::nativeLine( 5 ) ) == 54 );  // bottom row, 9 + 3 + 2

        // Native selector 6 is the downward diagonal, 6 + 2 + 3.
        t.board = 645729183;
        t.mask = 23;
        expect( t.finish( Ticket::nativeLine( 6 ) ) == 252 );
        expect( t.finish( Ticket::nativeLine( 6 ) ) == -1 );
      }

      {
        using namespace Sapphire::World::Cactpot;
        std::mt19937 rng( 20240101 );

        Ticket t;
        expect( !t.active() );
        expect( !t.pick( 1 ) );        // early pick rejected
        expect( t.finish( 1 ) == -1 );  // early finish rejected

        for( unsigned count = 1; count <= 3; ++count )
        {
          expect( t.buy( 1, rng ) && t.valid() && t.used == count );
          expect( !t.buy( 1, rng ) && !t.buy( 2, rng ) );
          expect( t.finish( 1 ) == -1 );
          for( int position = 1; position <= 9; ++position )
            t.pick( position );
          expect( t.finish( 1 ) > 0 );
          expect( !t.active() && t.finish( 1 ) == -1 );
        }
        expect( !t.buy( 1, rng ) && t.buy( 2, rng ) && t.used == 1 );

        Ticket k;
        k.day = 3; k.used = 1; k.board = 123456789; k.mask = 1;
        expect( k.valid() );
        expect( k.pick( 2 ) && k.pick( 3 ) && k.pick( 4 ) ); // 4 reveals total
        expect( !k.pick( 5 ) );                              // 5th reveal rejected
        expect( k.valid() );
        expect( k.finish( 1 ) == 10000 ); // row 1: 1+2+3 = 6

        k.day = 3; k.used = 1; k.board = 123456789; k.mask = 1;
        k.pick( 4 ); k.pick( 7 ); k.pick( 8 );
        expect( k.finish( 3 ) == 3600 );  // row 3: 7+8+9 = 24

        k.day = 3; k.used = 1; k.board = 123456789; k.mask = 1;
        k.pick( 3 ); k.pick( 6 ); k.pick( 9 );
        expect( k.finish( 6 ) == 119 );   // col 3: 3+6+9 = 18

        k.day = 3; k.used = 1; k.board = 123456789; k.mask = 1;
        k.pick( 5 ); k.pick( 6 ); k.pick( 9 );
        expect( k.finish( 8 ) == 180 );   // diag: 3+5+7 = 15

        Ticket d;
        d.day = 3; d.used = 1; d.board = 123456789; d.mask = 1;
        expect( !d.pick( 0 ) && !d.pick( 10 ) ); // out-of-range positions
        expect( d.pick( 2 ) );
        expect( !d.pick( 2 ) );          // duplicate cell rejected
        expect( d.pick( 3 ) && d.pick( 4 ) );
        expect( Ticket::popcount( d.mask ) == 4 );
        expect( d.valid() );
        expect( d.finish( 0 ) == -1 && d.finish( 9 ) == -1 ); // out-of-range lines
        expect( d.finish( 4 ) == 108 );  // col 1: 1+4+7 = 12

        Ticket s;
        s.day = 3; s.used = 1; s.board = 123456789; s.mask = 0x3;
        expect( s.show() == "12???????" );

        Ticket v;
        v.day = 3; v.used = 1; v.board = 112345678; v.mask = 1;
        expect( !v.valid() );            // duplicate digit
        v.board = 123456789; v.used = 4;
        expect( !v.valid() );            // used > 3
        v.used = 1; v.mask = 0x1F;
        expect( !v.valid() );            // 5 reveals
        v.mask = 0;
        expect( v.valid() );
      }

      {
        Frontline::Match afk; afk.update( 1, 0, -15, -200 );
        afk.update( static_cast< uint64_t >( Frontline::Match::DURATION_MS ) + 1, 0, -15, -200 );
        expect( afk.done && afk.rank == 0 && afk.captures == 0 );
        Frontline::Match gap; gap.update( 1, 0, -15, -163 ); gap.update( 1000, 0, -15, -163 );
        gap.update( 11000, 0, -15, -163 );
        expect( gap.holdMs == 0 && gap.captures == 0 );
      }

      expect( FcBonuses::value( company, FcBonuses::Battle, 100 ) == 5 );
      company.getActiveActionTimeLeftArr()[ 0 ] = 100;
      expect( FcBonuses::value( company, FcBonuses::Battle, 100 ) == 0 );
      company.getActiveActionIdArr()[ 0 ] = 31;
      company.getActiveActionTimeLeftArr()[ 0 ] = 200;
      expect( FcBonuses::value( company, FcBonuses::Battle, 100 ) == 10 );
      company.getActiveActionIdArr()[ 0 ] = 61;
      company.getActiveActionTimeLeftArr()[ 0 ] = 200;
      expect( FcBonuses::value( company, FcBonuses::Battle, 100 ) == 15 );
      expect( FcBonuses::value( company, FcBonuses::Buddy, 100 ) == 0 );
      company.getActiveActionIdArr()[ 0 ] = 46;
      expect( FcBonuses::reduce( 500, FcBonuses::value( company, FcBonuses::Teleport, 100 ) ) == 350 );
      company.getActiveActionIdArr()[ 0 ] = 43;
      expect( FcBonuses::value( company, FcBonuses::FoodMinutes, 100 ) == 10 );
      company.getActiveActionIdArr()[ 0 ] = 74;
      expect( FcBonuses::reduce( 300, FcBonuses::value( company, FcBonuses::GearWear, 100 ) ) == 210 );
      company.setFcStatus( Common::FreeCompanyStatus::InviteComplete );
      expect( FcBonuses::value( company, FcBonuses::GearWear, 100 ) == 0 );
    }

    // slot256: boundary slots accepted, equal slots rejected
    {
      FcActivityHistory h;
      h.record( 100, 1, 1, 256, FcActivityHistory::Activity::Hunt );
      expect( h.size() == 1 );
      h.record( 101, 1, 1, 1, FcActivityHistory::Activity::Hunt );
      expect( h.size() == 1 );
    }

    // roundtrip logged activities
    {
      FcActivityHistory h;
      h.record( 100, 2, 3, 4, FcActivityHistory::Activity::Hunt );
      h.record( 200, 3, 5, 6, FcActivityHistory::Activity::Duty );
      h.record( 300, 4, 7, 8, FcActivityHistory::Activity::Meeting );
      std::istringstream in( h.write() );
      FcActivityHistory g;
      g.read( in );
      if( g.size() != 3 ) return false;
      const auto& r = g.recent();
      expect( r[ 0 ].timestamp == 100 && r[ 0 ].company == 2 &&
              r[ 0 ].firstSlot == 3 && r[ 0 ].secondSlot == 4 &&
              r[ 0 ].activity == 0 );
      expect( r[ 1 ].timestamp == 200 && r[ 1 ].company == 3 &&
              r[ 1 ].firstSlot == 5 && r[ 1 ].secondSlot == 6 &&
              r[ 1 ].activity == 1 );
      expect( r[ 2 ].timestamp == 300 && r[ 2 ].company == 4 &&
              r[ 2 ].firstSlot == 7 && r[ 2 ].secondSlot == 8 &&
              r[ 2 ].activity == 2 );
    }

    // repeated pair (reversed order) throttled within cooldown
    {
      FcActivityHistory h;
      h.record( 100, 1, 2, 3, FcActivityHistory::Activity::Hunt );
      h.record( 200, 1, 3, 2, FcActivityHistory::Activity::Hunt ); // reversed, throttled
      expect( h.size() == 1 );
      h.record( 200, 1, 2, 3, FcActivityHistory::Activity::Duty ); // different activity
      expect( h.size() == 2 );
      h.record( 4100, 1, 2, 3, FcActivityHistory::Activity::Hunt ); // past cooldown
      expect( h.size() == 3 );
    }

    // bound 24
    {
      FcActivityHistory h;
      for( uint16_t i = 0; i < 40; ++i )
        h.record( i, 1, static_cast< uint16_t >( i + 1 ),
                  static_cast< uint16_t >( ( ( i + 1 ) % 256 ) + 1 ),
                  FcActivityHistory::Activity::Hunt );
      if( h.size() != 24 ) return false;
      const auto& r = h.recent();
      expect( r.front().timestamp == 16 && r.back().timestamp == 39 );
    }

    // invalid history slot rejected on record and read
    {
      FcActivityHistory h;
      h.record( 100, 1, 0, 2, FcActivityHistory::Activity::Hunt );   // slot 0
      h.record( 100, 1, 1, 257, FcActivityHistory::Activity::Hunt );  // slot 257
      h.record( 100, 0, 1, 2, FcActivityHistory::Activity::Hunt );   // company 0
      h.record( 100, 7, 1, 2, FcActivityHistory::Activity::Hunt );    // company 7
      expect( h.size() == 0 );
      std::istringstream in( "100 1 0 2 0\n100 1 1 257 0\n100 1 1 2 3\n100 1 1 2 0\n" );
      FcActivityHistory g;
      g.read( in );
      if( g.size() != 1 ) return false;
      expect( g.recent()[ 0 ].firstSlot == 1 && g.recent()[ 0 ].secondSlot == 2 );
    }

    // overnight schedules
    {
      expect( fcIsActive( 1, 20 ) && fcIsActive( 1, 23 ) &&
              fcIsActive( 1, 0 ) && fcIsActive( 1, 5 ) &&
              !fcIsActive( 1, 6 ) && !fcIsActive( 1, 19 ) ); // 20->6
      expect( fcIsActive( 4, 18 ) && fcIsActive( 4, 3 ) &&
              !fcIsActive( 4, 4 ) && !fcIsActive( 4, 17 ) ); // 18->4
      expect( !fcIsActive( 0, 12 ) && !fcIsActive( 7, 12 ) &&
              !fcIsActive( 1, 24 ) ); // invalid keys/hour
      expect( sameCompany( 3, 3 ) && !sameCompany( 3, 4 ) &&
              !sameCompany( 0, 0 ) && !sameCompany( 7, 7 ) );

      return ok;
    }
  }
}

namespace Sapphire::World::Tests
{
  namespace FcWire = Network::Packets::WorldPackets::Server;
  static_assert( offsetof( FcWire::FcHierarchy, Count ) == 0 );
  static_assert( offsetof( FcWire::FcHierarchy, SortNo ) == 2 );
  static_assert( offsetof( FcWire::FcHierarchy, HierarchyName ) == 3 );
  static_assert( offsetof( FcWire::FcHierarchy, Authority ) == 56 );
  static_assert( sizeof( FcWire::FcHierarchy ) == 88 );
  static_assert( offsetof( FcWire::FcHierarchyLite, Count ) == 8 );
  static_assert( offsetof( FcWire::FcHierarchyLite, Authority ) == 16 );
  static_assert( sizeof( FcWire::FcHierarchyLite ) == 48 );

  bool testFreeCompany( Entity::Player& owner, Entity::Player& other, const std::vector< std::string >& companionNames,
                        const std::vector< uint32_t >& companionActorIds )
  {
    auto& fcMgr = Common::Service< Manager::FreeCompanyMgr >::ref();

    // Only use a temporary petition if the owner has no existing free company.
    if( fcMgr.getPlayerFreeCompany( owner.getCharacterId() ) )
      return true;

    std::string fcName = "FC" + std::to_string( owner.getCharacterId() );
    if( fcName.size() > 19 )
      fcName.resize( 19 );
    const std::string fcTag = "XIV";

    // Scoped cleanup: always disband any created company and restore currency.
    struct FcGuard
    {
      Entity::Player& owner;
      Manager::FreeCompanyMgr& fcMgr;
      const uint32_t originalGil;
      ~FcGuard()
      {
        if( fcMgr.getPlayerFreeCompany( owner.getCharacterId() ) )
          fcMgr.disband( owner );
        const auto gil = owner.getCurrency( Common::CurrencyType::Gil );
        if( gil < originalGil )
          owner.addCurrency( Common::CurrencyType::Gil, originalGil - gil );
        else if( gil > originalGil )
          owner.removeCurrency( Common::CurrencyType::Gil, gil - originalGil );
      }
    } guard{ owner, fcMgr, owner.getCurrency( Common::CurrencyType::Gil ) };

    // Creating the petition costs nothing, even with zero Gil.
    const auto gilBackup = owner.getCurrency( Common::CurrencyType::Gil );
    owner.removeCurrency( Common::CurrencyType::Gil, gilBackup );
    if( owner.getCurrency( Common::CurrencyType::Gil ) != 0 )
      return false;

    const auto pFc = fcMgr.createFreeCompany( fcName, fcTag, owner );
    if( !pFc || owner.getCurrency( Common::CurrencyType::Gil ) != 0 )
      return false;

    // Duplicate petitions must be rejected.
    if( fcMgr.createFreeCompany( fcName, fcTag, owner ) )
      return false;

    if( !fcMgr.requestInvite( owner, other, true ) ||
        !fcMgr.answerInvite( owner, other, true, false ) ||
        fcMgr.answerInvite( owner, other, true, true ) ||
        fcMgr.answerInvite( other, owner, true, true ) )
      return false;
    // --- accept: other signs the open petition
    if( !fcMgr.requestInvite( owner, other, true ) )
      return false;
    if( !fcMgr.answerInvite( owner, other, true, true ) )
      return false;
    if( !fcMgr.getPlayerFreeCompany( other.getCharacterId() ) )
      return false;

    // --- reload: a second manager resolves other -> same fc id
    {
      Manager::FreeCompanyMgr mgr2;
      if( !mgr2.loadFreeCompanies() )
        return false;
      const auto pFc2 = mgr2.getPlayerFreeCompany( other.getCharacterId() );
      if( !pFc2 || pFc2->getId() != pFc->getId() )
        return false;
    }

    // --- withdraw: other removes themself from the company
    if( !fcMgr.remove( other, other.getCharacterId() ) )
      return false;
    if( fcMgr.getPlayerFreeCompany( other.getCharacterId() ) )
      return false;

    // Foreign (non-companion) names must be rejected.
    if( fcMgr.inviteCompanion( owner, "NoSuchCompanion", true ) )
      return false;

    // Three companion signatures complete the petition.
    for( const auto& name : companionNames )
      if( !fcMgr.inviteCompanion( owner, name, true ) || fcMgr.inviteCompanion( owner, name, true ) )
        return false;
    if( pFc->getFcStatus() != Common::FreeCompanyStatus::InviteComplete )
      return false;

    Manager::FreeCompanyMgr reloaded;
    if( !reloaded.loadFreeCompanies() )
      return false;
    auto saved = reloaded.getPlayerFreeCompany( owner.getCharacterId() );
    if( !saved || saved->getFcStatus() != Common::FreeCompanyStatus::InviteComplete ||
        saved->getMemberIdList() != pFc->getMemberIdList() )
      return false;

    // A master change must not reassign or orphan the founder's companions.
    {
      auto synthetic = *saved;
      if( synthetic.getRosterOwnerId() != owner.getCharacterId() )
        return false;
      synthetic.setMasterId( fcMgr.companionId( pFc->getId(), 1 ) );
      for( size_t slot = 0; slot < companionNames.size(); ++slot )
      {
        if( fcMgr.memberName( synthetic, Manager::FreeCompanyMgr::companionId( pFc->getId(), slot ) ) !=
            companionNames[ slot ] )
          return false;
      }
      if( !fcMgr.memberName( synthetic, Manager::FreeCompanyMgr::companionId( pFc->getId() + 1, 0 ) ).empty() )
        return false;
    }

    // A pending petition must not expose an active profile.
    if( Network::Packets::WorldPackets::Server::makeCompanyProfile(
        owner, companionActorIds.front(), 0 )->data().FreeCompanyID != 0 )
      return false;

    // A pending petition must not resolve an active companion either.
    if( fcMgr.activeCompanion( owner, *pFc, fcMgr.companionId( pFc->getId(), 0 ) ) )
      return false;

    // Insufficient payment must fail.
    if( fcMgr.submit( owner ) )
      return false;

    // With sufficient funds, submit charges exactly 15000 gil once.
    owner.addCurrency( Common::CurrencyType::Gil, 15000 );
    if( !fcMgr.submit( owner ) )
      return false;
    if( owner.getCurrency( Common::CurrencyType::Gil ) != 0 )
      return false;
    if( pFc->getFcStatus() != Common::FreeCompanyStatus::Normal )
      return false;

    if( fcMgr.submit( owner ) || fcMgr.remove( other, owner.getCharacterId() ) ||
        !reloaded.loadFreeCompanies() )
      return false;
    saved = reloaded.getPlayerFreeCompany( owner.getCharacterId() );
    if( !saved || saved->getFcStatus() != Common::FreeCompanyStatus::Normal )
      return false;

    // Duplicate submit with sufficient funds must not charge a second fee.
    owner.addCurrency( Common::CurrencyType::Gil, 15000 );
    if( fcMgr.submit( owner ) || owner.getCurrency( Common::CurrencyType::Gil ) != 15000 )
      return false;
    owner.removeCurrency( Common::CurrencyType::Gil, 15000 );

    // Every companion must be a member of the new company.
    size_t memberCount = 0;
    for( const auto actorId : companionActorIds )
    {
      if( fcMgr.companionCompany( owner, actorId ) != pFc )
        return false;
      ++memberCount;
    }
    if( memberCount < 3 )
      return false;

    owner.calculateStats();
    // Company action 38 grants +10 Gathering exactly once while active.
    const auto gatheringBefore = owner.getStatValue( Common::BaseParam::Gathering );
    pFc->getActiveActionIdArr()[ 0 ] = 38;
    pFc->getActiveActionTimeLeftArr()[ 0 ] = UINT32_MAX;
    owner.calculateStats();
    if( owner.getStatValue( Common::BaseParam::Gathering ) != gatheringBefore + 10 )
      return false;
    owner.calculateStats();
    if( owner.getStatValue( Common::BaseParam::Gathering ) != gatheringBefore + 10 )
      return false;
    if( FcBonuses::value( other, FcBonuses::Gathering ) != 0 )
      return false;
    pFc->getActiveActionTimeLeftArr()[ 0 ] = 0;
    owner.calculateStats();
    if( owner.getStatValue( Common::BaseParam::Gathering ) != gatheringBefore )
      return false;
    pFc->getActiveActionIdArr()[ 0 ] = 0;

    // Company action 1 grants +5% EXP exactly once while active.
    const auto expBefore = owner.getCurrentExp();
    const auto restedBefore = owner.restedExp();
    auto& mgr = Common::Service< Manager::PlayerMgr >::ref();
    owner.restedExp() = {};
    owner.setCurrentExp( 0 );
    pFc->getActiveActionIdArr()[ 0 ] = 1;
    pFc->getActiveActionTimeLeftArr()[ 0 ] = UINT32_MAX;
    owner.calculateStats();
    const auto reward = mgr.onGainExp( owner, 100 );
    const auto expBoosted = mgr.onGainExp( owner, 100, Manager::PlayerMgr::ExpSource::Monster );
    pFc->getActiveActionTimeLeftArr()[ 0 ] = 0;
    owner.calculateStats();
    const auto expUnboosted = mgr.onGainExp( owner, 100, Manager::PlayerMgr::ExpSource::Monster );
    owner.setCurrentExp( expBefore );
    owner.restedExp() = restedBefore;
    pFc->getActiveActionIdArr()[ 0 ] = 0;
    if( expBoosted != expUnboosted + 5 || reward != 100 )
      return false;

    // Earned currency gains 5% at tier I, up to the cap.
    {
      const Common::CurrencyType types[] = {
        Common::CurrencyType::WolfMark,
        Common::CurrencyType::StormSeal,
        Common::CurrencyType::Mgp,
      };
      const uint16_t actionIds[] = { 5, 6, 17 };

      for( size_t i = 0; i < 3; ++i )
      {
        const auto type = types[ i ];
        const auto balance = owner.getCurrency( type );

        pFc->getActiveActionIdArr()[ 0 ] = actionIds[ i ];
        pFc->getActiveActionTimeLeftArr()[ 0 ] = UINT32_MAX;

        if( owner.addEarnedCurrency( type, 100, balance + 1000 ) != 105 )
          return false;

        // Cap limits the earned amount.
        if( owner.addEarnedCurrency( type, 100, owner.getCurrency( type ) + 10 ) != 10 )
          return false;

        // Expired action grants no bonus.
        pFc->getActiveActionTimeLeftArr()[ 0 ] = 0;
        if( owner.addEarnedCurrency( type, 100, owner.getCurrency( type ) + 1000 ) != 100 )
          return false;

        // Preserve currency balance.
        const auto after = owner.getCurrency( type );
        if( after > balance )
          owner.removeCurrency( type, after - balance );

        pFc->getActiveActionIdArr()[ 0 ] = 0;
      }
    }

    // Non-bonus currency respects the cap; Gil balance is zero here.
    if( owner.addEarnedCurrency( Common::CurrencyType::Gil, 100, 10 ) != 10 ||
        owner.getCurrency( Common::CurrencyType::Gil ) != 10 )
      return false;
    owner.removeCurrency( Common::CurrencyType::Gil, 10 );

    // Companion profile resolves and reports the master's name.
    const auto profile = Network::Packets::WorldPackets::Server::makeCompanyProfile(
      owner, companionActorIds.front(), 0 );
    if( profile->data().FreeCompanyID != pFc->getId() )
      return false;
    if( std::string( profile->data().MasterCharacterName ) != owner.getName() )
      return false;

    // Active companions resolve by stable member id.
    std::vector< uint64_t > memberIds;
    for( size_t slot = 0; slot < companionActorIds.size(); ++slot )
      memberIds.push_back( fcMgr.companionId( pFc->getId(), slot ) );
    for( const auto memberId : memberIds )
      if( !fcMgr.activeCompanion( owner, *pFc, memberId ) )
        return false;

    // Guards: a non-companion member id and a wrong viewer must not resolve.
    if( fcMgr.activeCompanion( owner, *pFc, owner.getCharacterId() ) )
      return false;
    if( fcMgr.activeCompanion( other, *pFc, memberIds.front() ) )
      return false;

    if( saved->getHierarchyType( owner.getCharacterId() ) != 0 ||
        saved->getHierarchyType( memberIds.front() ) != 2 )
      return false;

    // Regression: custom rank ids, rank-removal reassignment and member memos round trip.
    {
      auto staged = *saved;
      const auto rankedId = memberIds.front();
      const auto customRank = staged.ranks().add( "Custom" );
      if( customRank < 3 || !staged.getMemberDetails( rankedId ) )
        return false;
      staged.getMemberDetails( rankedId )->hierarchyId = static_cast< uint8_t >( customRank );
      staged.getMemberDetails( rankedId )->memo = "regression memo";
      staged.setFcBoard( "Company board" );
      staged.setFcMotto( "Company motto" );
      staged.setActivity( 257 );
      staged.setRole( 17 );
      staged.setActiveTime( 2 );
      staged.setJoinRequest( 1 );
      staged.setRank( 8 );
      staged.setCredit( 60000 );
      staged.history.add( { owner.getCharacterId(), 1234, 1, 27, 0, "Test Member", "" } );
      const auto authRank = static_cast< uint8_t >( customRank );
      staged.ranks().rows[ authRank ].permissions[ 1 ] = 0x02;
      if( !staged.hasAuthority( rankedId, FreeCompany::Board ) || staged.hasAuthority( rankedId, FreeCompany::Memo ) ||
          !staged.hasAuthority( staged.getMasterId(), FreeCompany::Memo ) ||
          staged.hasAuthority( 0, FreeCompany::Board ) )
        return false;
      using namespace Sapphire::World::FcActions;
      if( !buy( staged, 1, 3500, 5, 10 ) || staged.getCredit() != 56500 )
        return false;
      if( !fcMgr.dbUpdateFc( staged, saved.get() ) || !reloaded.loadFreeCompanies() )
        return false;
      saved = reloaded.getPlayerFreeCompany( owner.getCharacterId() );
      if( !saved || saved->history.entries.size() != 1 || saved->history.entries.front().type != 27 ||
          saved->history.entries.front().name != "Test Member" || !saved->hasAuthority( rankedId, FreeCompany::Board ) ||
          saved->getFcBoard() != "Company board" || saved->getHierarchyType( rankedId ) != customRank ||
          saved->getMemberDetails( rankedId )->memo != "regression memo" ||
          saved->getFcMotto() != "Company motto" || saved->getActivity() != 257 ||
          saved->getRole() != 17 || saved->getActiveTime() != 2 || saved->getJoinRequest() != 1 ||
          saved->getActionStockArr()[ 0 ] != 1 || saved->getCredit() != 56500 )
        return false;

      if( !staged.removeRank( static_cast< uint8_t >( customRank ) ) )
        return false;
      staged.getMemberDetails( rankedId )->memo.clear();
      staged.history = pFc->history;
      staged.setFcBoard( pFc->getFcBoard() );
      staged.setFcMotto( pFc->getFcMotto() );
      staged.setActivity( pFc->getActivity() );
      staged.setRole( pFc->getRole() );
      staged.setActiveTime( pFc->getActiveTime() );
      staged.setJoinRequest( pFc->getJoinRequest() );
      staged.setRank( pFc->getRank() );
      staged.setCredit( pFc->getCredit() );
      if( !discard( staged, 0 ) )
        return false;
      if( !fcMgr.dbUpdateFc( staged, saved.get() ) || !reloaded.loadFreeCompanies() )
        return false;
      saved = reloaded.getPlayerFreeCompany( owner.getCharacterId() );
      if( !saved || !saved->getMemberDetails( rankedId ) || saved->getMemberDetails( rankedId )->hierarchyId != 2 ||
          saved->getFcBoard() != pFc->getFcBoard() || !saved->getMemberDetails( rankedId )->memo.empty() ||
          saved->getFcMotto() != pFc->getFcMotto() || saved->getActivity() != pFc->getActivity() ||
          saved->getRole() != pFc->getRole() || saved->getActiveTime() != pFc->getActiveTime() ||
          saved->getJoinRequest() != pFc->getJoinRequest() || saved->getActionStockArr() != pFc->getActionStockArr() ||
          saved->ranks().exists( static_cast< uint8_t >( customRank ) ) )
        return false;
    }

    {
      auto staged = *saved;
      const auto masterId = owner.getCharacterId();
      const auto officerId = memberIds.at( 0 );
      const auto memberId = memberIds.at( 1 );
      const auto customRank = static_cast< uint8_t >( staged.ranks().add( "Delegated" ) );
      if( customRank < 3 || customRank >= CompanyRanks::MaxRanks || !staged.getMemberDetails( officerId ) || !staged.getMemberDetails( memberId ) )
        return false;

      // denied: self
      if( staged.canAssignRank( masterId, masterId, customRank ) )
        return false;
      // denied: rank 0
      if( staged.canAssignRank( masterId, officerId, 0 ) )
        return false;
      // denied: target not a member
      if( staged.canAssignRank( masterId, static_cast< uint64_t >( -1 ), customRank ) )
        return false;
      // allowed: master
      if( !staged.canAssignRank( masterId, officerId, customRank ) )
        return false;

      staged.getMemberDetails( officerId )->hierarchyId = 1;
      // denied: actor lacks Promotion authority
      if( staged.canAssignRank( officerId, memberId, customRank ) )
        return false;

      // Only a lower rank may be edited. A delegate cannot grant unowned permissions.
      auto after = staged;
      if( !after.ranks().rename( customRank, "Scout" ) || staged.canEditRanks( officerId, after ) )
        return false;
      staged.ranks().rows[ 1 ].permissions[ 0 ] |= 0x04;
      after.ranks().rows[ 1 ] = staged.ranks().rows[ 1 ];
      if( !staged.canEditRanks( officerId, after ) )
        return false;
      after.ranks().rows[ customRank ].permissions[ 0 ] = 0x01;
      if( staged.canEditRanks( officerId, after ) )
        return false;
      after = staged;
      if( !after.ranks().rename( 1, "Self" ) || staged.canEditRanks( officerId, after ) )
        return false;
      after = staged;
      std::swap( after.ranks().rows[ 1 ].sort, after.ranks().rows[ 2 ].sort );
      if( staged.canEditRanks( officerId, after ) )
        return false;

      // Promotion and rank editing are independent grants.
      const auto officerRankId = staged.getMemberDetails( officerId )->hierarchyId;
      staged.ranks().rows[ officerRankId ].permissions[ 1 ] |= 0x01;

      // denied: target (master) not strictly lower than actor
      if( staged.canAssignRank( officerId, masterId, customRank ) )
        return false;
      // denied: new rank not strictly lower than actor (equal sort)
      if( staged.canAssignRank( officerId, memberId, officerRankId ) )
        return false;
      // denied: new rank grants rights actor lacks
      staged.ranks().rows[ customRank ].permissions[ 0 ] |= 0x01;
      if( staged.canAssignRank( officerId, memberId, customRank ) )
        return false;
      // allowed: new rank rights are a subset of actor's rights
      staged.ranks().rows[ officerRankId ].permissions[ 0 ] |= 0x01;
      if( !staged.canAssignRank( officerId, memberId, customRank ) )
        return false;
    }

    uint16_t expectedOnline = static_cast< uint16_t >( memberIds.size() );
    if( owner.isConnected() )
      ++expectedOnline;
    if( fcMgr.onlineMemberCount( owner, *pFc ) != expectedOnline ||
        profile->data().OnlineMemberCount != expectedOnline )
      return false;

    // Dismissal must persist: the dismissed companion loses membership, the rest keep theirs.
    const auto removedActorId = fcMgr.companionId( pFc->getId(), 0 );
    if( !fcMgr.remove( owner, removedActorId ) )
      return false;
    if( pFc->getFcStatus() != Common::FreeCompanyStatus::Normal )
      return false;
    if( fcMgr.companionCompany( owner, companionActorIds.front() ) == pFc )
      return false;
    for( size_t i = 1; i < companionActorIds.size(); ++i )
      if( fcMgr.companionCompany( owner, companionActorIds[ i ] ) != pFc )
        return false;

    // Dismissal clears the companion's profile.
    if( Network::Packets::WorldPackets::Server::makeCompanyProfile(
      owner, companionActorIds.front(), 0 )->data().FreeCompanyID != 0 )
      return false;

    // The dismissed companion may rejoin.
    if( !fcMgr.inviteCompanion( owner, companionNames.front(), false ) )
      return false;
    if( fcMgr.companionCompany( owner, companionActorIds.front() ) != pFc )
      return false;

    // --- kick: owner re-invites, other accepts, owner removes other
    if( !fcMgr.requestInvite( owner, other, false ) )
      return false;
    if( !fcMgr.answerInvite( owner, other, false, true ) )
      return false;
    if( !fcMgr.getPlayerFreeCompany( other.getCharacterId() ) )
      return false;
    if( !fcMgr.remove( owner, other.getCharacterId() ) )
      return false;
    if( fcMgr.getPlayerFreeCompany( other.getCharacterId() ) )
      return false;

    if( !fcMgr.disband( owner ) || fcMgr.getPlayerFreeCompany( owner.getCharacterId() ) )
      return false;

    // --- command() integration: create -> duplicate -> sign -> status -> cancel confirm -> reload absence
    if( !fcMgr.command( owner, "!fc create XIV " + fcName ) )
      return false;
    const auto pCmdFc = fcMgr.getPlayerFreeCompany( owner.getCharacterId() );
    if( !pCmdFc )
      return false;
    const auto cmdFcId = pCmdFc->getId();
    fcMgr.command( owner, "!fc create XIV " + fcName );
    const auto pCmdFcDup = fcMgr.getPlayerFreeCompany( owner.getCharacterId() );
    if( !pCmdFcDup || pCmdFcDup->getId() != cmdFcId )
      return false;
    if( !fcMgr.command( owner, "!fc sign " + companionNames.front() ) )
      return false;
    if( pCmdFc->getMemberIdList().size() != 2 || !fcMgr.command( owner, "!fc status" ) )
      return false;
    if( !fcMgr.command( owner, "!fc cancel confirm" ) )
      return false;
    if( fcMgr.getPlayerFreeCompany( owner.getCharacterId() ) )
      return false;
    {
      Manager::FreeCompanyMgr reloaded;
      if( !reloaded.loadFreeCompanies() )
        return false;
      if( reloaded.getPlayerFreeCompany( owner.getCharacterId() ) )
        return false;
    }
    Logger::info( "Free Company petition, consent, payment, reload and membership passed" );
    return true;
  }
}
