#include <ScriptObject.h>
#include <Actor/Player.h>
#include "../../xiv_offline/OfflineMode.h"

using namespace Sapphire;

class SmallTalk :
  public Sapphire::ScriptAPI::EventScript
{
public:
  SmallTalk() :
    Sapphire::ScriptAPI::EventScript( 0x000B0000 )
  {
  }

  void onTalk( uint32_t eventId, Entity::Player& player, uint64_t actorId ) override
  {
    constexpr uint32_t retainerDesk = 720905;
    constexpr auto retainerUnlock = static_cast< Common::UnlockEntry >( 3 );
    const bool locked = eventId == retainerDesk && Common::isOfflineSession() && !player.hasReward( retainerUnlock );
    eventMgr().playScene( player, eventId, locked ? 3 : 0, HIDE_HOTBAR, { 0 }, nullptr );
  }
};

EXPOSE_SCRIPT( SmallTalk );
