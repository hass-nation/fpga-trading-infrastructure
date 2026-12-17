#pragma once
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <numeric>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>
namespace benchmark{
struct Config{std::size_t warmup{2},samples{15},operations{};};
inline Config parse(int argc,char**argv,std::string_view operation_flag,std::size_t default_operations){Config c;c.operations=default_operations;for(int i=1;i<argc;i+=2){if(i+1==argc)throw std::invalid_argument("missing benchmark option value");std::string_view flag=argv[i];auto value=std::stoull(argv[i+1]);if(flag=="--warmup")c.warmup=value;else if(flag=="--samples")c.samples=value;else if(flag==operation_flag)c.operations=value;else throw std::invalid_argument("unknown benchmark option");}if(!c.samples||!c.operations)throw std::invalid_argument("samples and operations must be positive");return c;}
template<class Function>std::vector<std::uint64_t>measure(const Config&c,Function function,std::uint64_t&checksum){for(std::size_t i=0;i<c.warmup;++i){std::uint64_t ignored{};function(ignored);}std::vector<std::uint64_t>out;out.reserve(c.samples);for(std::size_t i=0;i<c.samples;++i){std::uint64_t sample_checksum{};auto start=std::chrono::steady_clock::now();function(sample_checksum);auto end=std::chrono::steady_clock::now();checksum+=sample_checksum;out.push_back(std::chrono::duration_cast<std::chrono::nanoseconds>(end-start).count());}return out;}
inline std::uint64_t percentile(std::vector<std::uint64_t>values,unsigned percent){if(values.empty()||percent>100)throw std::invalid_argument("invalid percentile");std::sort(values.begin(),values.end());auto rank=(percent*values.size()+99)/100;return values[rank?rank-1:0];}
inline void distribution(std::ostream&out,const std::vector<std::uint64_t>&values){auto total=std::accumulate(values.begin(),values.end(),std::uint64_t{});out<<"{\"unit\":\"ns\",\"min\":"<<*std::min_element(values.begin(),values.end())<<",\"p50\":"<<percentile(values,50)<<",\"p90\":"<<percentile(values,90)<<",\"p99\":"<<percentile(values,99)<<",\"max\":"<<*std::max_element(values.begin(),values.end())<<",\"mean\":"<<double(total)/values.size()<<",\"samples\":[";for(std::size_t i=0;i<values.size();++i){if(i)out<<',';out<<values[i];}out<<"]}";}
inline const char*os(){
#if defined(__linux__)
 return "linux";
#elif defined(_WIN32)
 return "windows";
#elif defined(__APPLE__)
 return "macos";
#else
 return "unknown";
#endif
}
inline std::string compiler(){
#if defined(__clang__)
 return "clang-"+std::to_string(__clang_major__)+"."+std::to_string(__clang_minor__)+"."+std::to_string(__clang_patchlevel__);
#elif defined(__GNUC__)
 return "gcc-"+std::to_string(__GNUC__)+"."+std::to_string(__GNUC_MINOR__)+"."+std::to_string(__GNUC_PATCHLEVEL__);
#else
 return "unknown";
#endif
}
inline void metadata(std::ostream&out){auto sha=std::getenv("GITHUB_SHA");out<<"{\"os\":\""<<os()<<"\",\"compiler\":\""<<compiler()<<"\",\"cplusplus\":"<<__cplusplus<<",\"hardware_threads\":"<<std::thread::hardware_concurrency()<<",\"clock\":\"steady_clock\",\"ci\":"<<(std::getenv("CI")?"true":"false")<<",\"git_sha\":"<<(sha?("\""+std::string(sha)+"\""):"null")<<"}";}
}
