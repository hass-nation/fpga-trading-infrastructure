#include "benchmark_framework.hpp"
#include "durable_exchange.hpp"
using namespace trading;
namespace {
struct Temp {
 std::filesystem::path path;
 Temp(){char p[]="/tmp/replay-bench-XXXXXX";if(!::mkdtemp(p))throw std::runtime_error("mkdtemp failed");path=p;}
 ~Temp(){std::error_code ec;std::filesystem::remove_all(path,ec);}
};
void require(bool condition){if(!condition)throw std::runtime_error("recovery benchmark state mismatch");}
}
int main(int argc,char**argv){
 try{
  const auto config=benchmark::parse(argc,argv,"--commands",2000);
  if(config.operations>50000)throw std::invalid_argument("maximum 50000 commands");
  Temp tmp;auto compact=tmp.path/"checkpoint",full=tmp.path/"full";
  const VenueGenesis genesis{{1,2},{{{1,7},{},{}},{{2,7},{},{}}},
   {{{1,7},{1,100,100000,900,exchange::Side::buy}},{{2,7},{2,100,100000,900,exchange::Side::buy}}}};
  std::vector<ExecutionOrder> commands;std::vector<std::vector<ExecutionNotice>> responses;
  std::optional<exchange::RoutedQuote> quote1,quote2;
  {
   DurableVenue venue(compact,&genesis);
   for(std::size_t i=0;i<config.operations;++i){
    ExecutionOrder order{10000+i,static_cast<VenueId>(1+i%2),7,ExecutionSide::sell, i%3?100:101,1};
    auto response=venue.submit(order,i%11==0);
    commands.push_back(order);responses.push_back(response.response.notices);
   }
   quote1=venue.quote({1,7});quote2=venue.quote({2,7});
   std::filesystem::copy_file(compact,full);
   venue.checkpoint();
  }
  auto run=[&](const auto& path,std::size_t expected,std::uint64_t& checksum){
   DurableVenue venue(path);
   require(venue.command_count()==config.operations&&venue.replayed_commands()==expected);
   require(venue.quote({1,7})==quote1&&venue.quote({2,7})==quote2);
   for(auto i:{std::size_t{0},config.operations-1}){
    auto result=venue.submit(commands[i]);
    require(result.replayed&&result.response.notices==responses[i]);
    for(const auto& notice:result.response.notices)checksum+=notice.message_id;
   }
  };
  std::uint64_t full_sum=0,compact_sum=0;
  auto full_times=benchmark::measure(config,[&](auto&sum){run(full,config.operations,sum);},full_sum);
  auto compact_times=benchmark::measure(config,[&](auto&sum){run(compact,0,sum);},compact_sum);
  require(full_sum==compact_sum);
  std::cout<<"{\"metadata\":";benchmark::metadata(std::cout);
  std::cout<<",\"commands\":"<<config.operations<<",\"warmup\":"<<config.warmup
   <<",\"checksum\":"<<full_sum<<",\"full_log\":{\"bytes\":"<<std::filesystem::file_size(full)
   <<",\"replayed_commands\":"<<config.operations<<",\"recovery\":";
  benchmark::distribution(std::cout,full_times);
  std::cout<<"},\"checkpoint\":{\"bytes\":"<<std::filesystem::file_size(compact)
   <<",\"replayed_commands\":0,\"recovery\":";
  benchmark::distribution(std::cout,compact_times);std::cout<<"}}\n";
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
