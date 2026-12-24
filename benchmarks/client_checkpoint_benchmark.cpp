#include "benchmark_framework.hpp"
#include "reliable_execution.hpp"
using namespace trading;
namespace {
struct Temp{std::filesystem::path path;Temp(){char p[]="/tmp/client-bench-XXXXXX";if(!::mkdtemp(p))throw std::runtime_error("mkdtemp");path=p;}~Temp(){std::error_code ec;std::filesystem::remove_all(path,ec);}};
void require(bool v){if(!v)throw std::runtime_error("benchmark state mismatch");}
}
int main(int argc,char**argv){
 try{
  auto cfg=benchmark::parse(argc,argv,"--orders",2000);
  if(cfg.operations>50000)throw std::invalid_argument("maximum 50000 orders");
  Temp tmp;auto full=tmp.path/"full",packed=tmp.path/"packed";
  ExecutionTracker baseline;baseline.set_position(7,10);
  std::vector<SequencedFeedback> records;
  for(std::size_t i=0;i<cfg.operations;++i){
   baseline.register_order({1000+i,1,7,ExecutionSide::buy,100,1});
   auto id=records.size()+1;
   records.push_back({id,id,FeedbackKind::acknowledgement,1000+i,true,0,0,10+i});
   records.push_back({id+1,id+1,FeedbackKind::fill,1000+i,false,100,1,10+i});
  }
  persist_feedback_journal(full,records);std::filesystem::copy_file(full,packed);
  {DurableExecutionReceiver receiver(packed,baseline);require(receiver.checkpoint());}
  auto run=[&](const auto& path,std::uint64_t& sum){
   DurableExecutionReceiver receiver(path,baseline);
   require(receiver.accepted()==records.size()&&receiver.tracker().position(7)==Value(cfg.operations+10));
   require(!receiver.receive(notice_from(records.back()),999999));
   sum+=receiver.tracker().fills().back().received_ns+receiver.tracker().position(7);
  };
  std::uint64_t a=0,b=0;
  auto full_times=benchmark::measure(cfg,[&](auto& x){run(full,x);},a);
  auto packed_times=benchmark::measure(cfg,[&](auto& x){run(packed,x);},b);
  require(a==b&&load_feedback_journal(packed)==records);
  std::cout<<"{\"metadata\":";benchmark::metadata(std::cout);
  std::cout<<",\"orders\":"<<cfg.operations<<",\"records\":"<<records.size()<<",\"checksum\":"<<a
   <<",\"full\":{\"bytes\":"<<std::filesystem::file_size(full)<<",\"recovery\":";
  benchmark::distribution(std::cout,full_times);
  std::cout<<"},\"packed\":{\"bytes\":"<<std::filesystem::file_size(packed)<<",\"recovery\":";
  benchmark::distribution(std::cout,packed_times);std::cout<<"}}\n";
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
