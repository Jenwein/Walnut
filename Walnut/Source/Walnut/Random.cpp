#include "Random.h"

namespace Walnut {

	std::mt19937 Random::s_RandomEngine;
	std::uniform_int_distribution<uint32_t> Random::s_Distribution;

}