#include "order_book.hpp"
#include "reference_book.hpp"
#include <chrono>
#include <cstdint>
#include <iostream>
#include <random>
#include <string_view>
using namespace exchange;
template<class BookType,class Submit>std::uint64_t run(BookType&book,Submit submit,std::size_t count){std::mt19937 rng(0x5eed1234);auto start=std::chrono::steady_clock::now();for(std::size_t i=1;i<=count;++i){Order o{I(i),I(90+rng()%21),I(1+rng()%100),I(1+rng()%32),rng()%2?Side::buy:Side::sell};submit(book,o);}return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-start).count();}
int main(int argc,char**argv){std::size_t count=20000;if(argc==3&&std::string_view(argv[1])=="--events")count=std::stoull(argv[2]);Book fast({1,1,SelfTradePolicy::allow});ReferenceBook reference;auto fast_ns=run(fast,[](auto&b,Order o){b.submit_order(o);},count);auto reference_ns=run(reference,[](auto&b,Order o){b.submit(o);},count);std::cout<<"{\"seed\":1592594996,\"events\":"<<count<<",\"optimized_ns\":"<<fast_ns<<",\"reference_ns\":"<<reference_ns<<"}\n";}
