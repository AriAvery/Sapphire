#include "quest/classquest/relic/RelicReborn.h"

using namespace Sapphire;

// A Relic Reborn (Stardust Rod)
class JobBlm001 : public ScriptAPI::RelicReborn
{
public:
  JobBlm001() : RelicReborn( 66659 ) {}
};

EXPOSE_SCRIPT( JobBlm001 );
