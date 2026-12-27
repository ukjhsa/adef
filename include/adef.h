#ifndef ADEF_H
#define ADEF_H

/**
\mainpage ADEF

The API documentation.

\sa https://github.com/ukjhsa/adef to download the source code.
*/

#include <memory>
#include "System.h"

namespace adef {

class PrototypeManager;

/// Register all built-in ADEF prototype types into @p pm.
void register_type(PrototypeManager& pm);

/// Load configuration (`-file <path>` or default `config.json`) and build the System.
/// @exception std::runtime_error if arguments are invalid or the file cannot be loaded.
std::shared_ptr<System> init_adef(int argc, char *argv[]);

}

#endif
