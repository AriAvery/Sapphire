#include "quest/classquest/relic/RelicReborn.h"

using namespace Sapphire;

// A Relic Reborn (Gae Bolg)
class JobDrg001 : public ScriptAPI::RelicReborn
{
public:
  JobDrg001() : RelicReborn( 66658 ) {}
};

EXPOSE_SCRIPT( JobDrg001 );
