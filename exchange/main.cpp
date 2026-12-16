#include "replay.hpp"
#include <iostream>
int main(){exchange::Replay replay;std::string line;std::size_t n=0;
 while(std::getline(std::cin,line)){++n;if(line.empty())continue;
 try{for(auto f:replay.apply(line))std::cout<<n<<','<<f.maker<<','<<f.taker<<','<<f.price<<','<<f.qty<<'\n';}
 catch(const std::exception& e){std::cerr<<"line "<<n<<": "<<e.what()<<'\n';return 1;}}
}
