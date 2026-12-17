#include "benchmark_framework.hpp"
#include <stdexcept>
#define check(x) do{if(!(x))throw std::runtime_error("benchmark framework test failed");}while(false)
int main(){std::vector<std::uint64_t>v{9,1,5,3,7};check(benchmark::percentile(v,0)==1);check(benchmark::percentile(v,50)==5);check(benchmark::percentile(v,90)==9);check(benchmark::percentile(v,99)==9);bool failed=false;try{benchmark::percentile({},50);}catch(const std::invalid_argument&){failed=true;}check(failed);}
