#pragma once

// Freeze the approach time on takeoff. Retargeting or a change to the
// agent's movement speed must never rewind a fall.
static float traversalTime( const dtCrowdAgent& agent, const dtCrowdAgentAnimation& motion )
{
  const float speed = dtMax( 1.f, agent.params.maxSpeed );
  if( motion.startPos[ 1 ] - motion.endPos[ 1 ] < 0.6f )
    return dtVdist2D( motion.startPos, motion.endPos ) * 0.5f / speed;
  float lip[ 3 ];
  dtVlerp( lip, motion.startPos, motion.endPos, 0.55f );
  return dtVdist2D( motion.initPos, lip ) / speed;
}

// Called only for an active off-mesh animation. The corridor already starts
// at the landing polygon. Let Detour handle ordinary non-descending links.
static bool advanceFall( dtCrowdAgent& agent, dtCrowdAgentAnimation& motion )
{
  const float drop = motion.startPos[ 1 ] - motion.endPos[ 1 ];
  if( drop < 0.6f )
    return false;

  const float gravity = 19.6f;
  float lip[ 3 ];
  dtVlerp( lip, motion.startPos, motion.endPos, 0.55f );
  lip[ 1 ] = motion.startPos[ 1 ];
  const float approach = motion.tmax;
  const float duration = dtMathSqrtf( 2.f * drop / gravity );
  const float elapsed = motion.t - approach;
  dtVset( agent.vel, 0, 0, 0 );
  dtVset( agent.dvel, 0, 0, 0 );
  dtVset( agent.nvel, 0, 0, 0 );
  if( elapsed >= duration )
  {
    dtVcopy( agent.npos, motion.endPos );
    motion.active = false;
    agent.state = DT_CROWDAGENT_STATE_WALKING;
  }
  else if( elapsed < 0.f )
  {
    dtVlerp( agent.npos, motion.initPos, lip, motion.t / approach );
    dtVsub( agent.vel, lip, motion.initPos );
    dtVscale( agent.vel, agent.vel, 1.f / approach );
  }
  else
  {
    dtVlerp( agent.npos, lip, motion.endPos, elapsed / duration );
    agent.npos[ 1 ] = lip[ 1 ] - 0.5f * gravity * elapsed * elapsed;
    dtVsub( agent.vel, motion.endPos, lip );
    dtVscale( agent.vel, agent.vel, 1.f / duration );
    agent.vel[ 1 ] = -gravity * elapsed;
  }
  return true;
}
