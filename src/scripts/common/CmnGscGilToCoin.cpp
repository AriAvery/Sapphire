#include <ScriptObject.h>
#include <Actor/Player.h>

using namespace Sapphire;

class CmnGscGilToCoin : public Sapphire::ScriptAPI::EventScript
{
public:
  CmnGscGilToCoin() : Sapphire::ScriptAPI::EventScript( 721136 )
  {
  }

  void onTalk( uint32_t eventId, Entity::Player& player, uint64_t actorId ) override
  {
    Scene00000( player );
  }

  void Scene00000( Entity::Player& player )
  {
    eventMgr().playScene( player, getId(), 0, 0,
                          [ & ]( Entity::Player& player, const Event::SceneResult& result ) {
                            if( result.numOfResults < 2 || result.results.size() < 2 || result.getResult( 0 ) != 1 )
                              return;
                            const auto coins = result.getResult( 1 );
                            const auto before = player.getCurrency( Common::CurrencyType::Mgp );
                            if( !coins || coins > player.getCurrency( Common::CurrencyType::Gil ) / 10 )
                              return;
                            player.commitChange( [&]( Db::Transaction& )
                            {
                              player.removeCurrency( Common::CurrencyType::Gil, coins * 10 );
                              player.addCurrency( Common::CurrencyType::Mgp, coins );
                              return player.getCurrency( Common::CurrencyType::Mgp ) == before + coins;
                            } );
                          } );
  }
};

EXPOSE_SCRIPT( CmnGscGilToCoin );