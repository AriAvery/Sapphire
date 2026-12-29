#include "Emotes.h"
#include "Player.h"

#include <Exd/ExdData.h>
#include <Network/CommonActorControl.h>
#include <Network/Util/PacketUtil.h>
#include <Service.h>

namespace Sapphire::Entity::Emotes
{
  using namespace Common;
  using namespace Network::ActorControl;
  using Network::Util::Packet::sendActorControl;
  using Network::Util::Packet::sendActorControlTarget;

  static bool inEmoteMode( const Player& actor )
  {
    return actor.getStatus() == ActorStatus::Sitting || actor.getStatus() == ActorStatus::EmoteMode;
  }

  void leaveMode( Player& actor, const std::set< uint64_t >& viewers )
  {
    if( !actor.getPersistentEmote() )
    {
      return;
    }

    actor.setPersistentEmote( 0 );
    if( !actor.isAlive() || !inEmoteMode( actor ) )
    {
      return;
    }

    actor.setStatus( ActorStatus::Idle );
    sendActorControl( viewers, actor.getId(), SetStatus, static_cast< uint8_t >( ActorStatus::Idle ) );
  }

  void play( Player& actor, const std::set< uint64_t >& viewers, uint32_t emoteId, uint32_t flags, uint64_t targetId )
  {
    if( !actor.isAlive() || actor.getStatus() == ActorStatus::Dead )
    {
      return;
    }

    auto& exd = Service< Data::ExdData >::ref();
    const auto emote = exd.getRow< Excel::Emote >( emoteId );
    if( !emote || !emote->data().Category )
    {
      return;
    }

    const auto previous = inEmoteMode( actor ) ? actor.getPersistentEmote() : 0;
    const auto next = emote->data().Mode;
    const auto modeId = next ? next : previous;
    const auto mode = modeId ? exd.getRow< Excel::EmoteMode >( modeId ) : nullptr;
    if( modeId && !mode )
    {
      return;
    }

    const auto options = flags & ( MotionOnly | LogOnly );
    sendActorControlTarget( viewers, actor.getId(), Emote, emoteId, previous, options, 0, targetId );
    if( !mode || ( options & LogOnly ) )
    {
      return;
    }

    // A normal gesture ends a looping dance. Seated modes have a matching end emote.
    const auto endEmote = mode->data().EndEmote;
    if( !next || endEmote == emoteId )
    {
      if( !endEmote || previous == next )
      {
        leaveMode( actor, viewers );
      }
      return;
    }

    if( actor.getStance() != Stance::Passive )
    {
      actor.setStance( Stance::Passive );
    }
    actor.setAutoattack( false );
    actor.setPersistentEmote( next );
    actor.setStatus( static_cast< ActorStatus >( mode->data().ConditionMode ) );
    sendActorControl( viewers, actor.getId(), SetStatus, mode->data().ConditionMode, next );
  }
}
