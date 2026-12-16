#pragma once
#include "order_book.hpp"
#include <memory>
#include <sstream>
#include <string>
namespace exchange {
class Replay {
 std::map<std::string,std::unique_ptr<Book>> books;
public:
 Book& book(const std::string& symbol){auto& b=books[symbol];if(!b)b=std::make_unique<Book>();return *b;}
 std::vector<Fill> apply(const std::string& line){
  std::istringstream in(line);std::string op,symbol,side,extra;I id,p,q;
  if(!(in>>op>>symbol>>id))throw std::invalid_argument("bad event");
  if(op=="ADD"){if(!(in>>side>>p>>q)||(side!="B"&&side!="S")||(in>>extra))throw std::invalid_argument("bad ADD");return book(symbol).submit({id,p,q},side=="B");}
  if(op=="AMEND"){if(!(in>>p>>q)||(in>>extra))throw std::invalid_argument("bad AMEND");return book(symbol).amend(id,p,q);}
  if(op=="CANCEL"){if(in>>extra)throw std::invalid_argument("bad CANCEL");if(!book(symbol).cancel(id))throw std::invalid_argument("unknown order");return {};}
  throw std::invalid_argument("unknown event");
 }
};
}
