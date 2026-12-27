#include "quest/classquest/relic/RelicReborn.h"

using namespace Sapphire;

// A Relic Reborn (Yoshimitsu)
class JobNin001 : public ScriptAPI::RelicReborn
{
public:
  JobNin001() : RelicReborn( 67115 ) {}
};

EXPOSE_SCRIPT( JobNin001 );
