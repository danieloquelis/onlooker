// A core built without a cipher of its own (ONLOOKER_BUILTIN_CIPHER off):
// every link must be handed its platform's.

#include "secure.hpp"

namespace onlooker::link {

const onlooker_cipher* builtin_cipher() { return nullptr; }

}  // namespace onlooker::link
