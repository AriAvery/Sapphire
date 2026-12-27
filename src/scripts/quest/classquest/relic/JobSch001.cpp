#include "quest/classquest/relic/RelicReborn.h"

using namespace Sapphire;

// A Relic Reborn (Omnilex)
class JobSch001 : public ScriptAPI::RelicReborn
{
public:
  JobSch001() : RelicReborn( 66663 ) {}
};

EXPOSE_SCRIPT( JobSch001 );
