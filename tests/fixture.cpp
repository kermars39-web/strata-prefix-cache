#include "policy.hpp"
#include <functional>
#include <chrono>
#include <memory>
#include <stdexcept>
#include <cstdio>
#include <iostream>
#include <cassert>
#include <string>
using namespace std;
// CONSTANTS
struct Refused:runtime_error{using runtime_error::runtime_error;};
struct Engine{
 struct SeqState{vector<int> tokens; size_t total()const{return tokens.size();}};
 vector<int> v;
 function<void(int)> on_prefill_chunk;
 void use_lane(int){} int max_ctx(){return 524288;}
 vector<int> history(){return v;} void reset(){v.clear();}
 void load_state(const SeqState& s){v=s.tokens;}
 auto save_state(bool){return make_shared<SeqState>(SeqState{v});}
 void set_images(int){} size_t pos(){return v.size();}
 void prefill(const vector<int>& a,int){v.insert(v.end(),a.begin(),a.end());}
};
struct GenStats{int prompt_tokens,reused;double prompt_ms;};
struct ReadHints{bool cache=true;int images=0,keep=0;};
// CONV
struct Session{
 using State=shared_ptr<Engine::SeqState>;using Conv=CachedConv;
 shared_ptr<ConvCache>cache_=make_shared<ConvCache>();
 Engine e_; int lane_=0,turn_=12345; Conv live_;vector<int>prompt_;
 void read(const vector<int>&,GenStats&,const function<void(int,int)>&,const ReadHints&);
 void evict(size_t);void park_live_();void park();void checkpoint(Conv&);
 size_t bytes_held()const; State unload();void reload(const Engine::SeqState&);
};
// READ
// Each argument is the number of cache-clock ticks before the next reuse.
int main(int argc, char** argv){
 if(argc>1){
  Session s;
  auto& cache=*s.cache_;
  cache.budget=20000;
  vector<int> prompt(515,43);
  prompt[0]=s.turn_;prompt[1]=ROLE_SYSTEM;prompt[512]=s.turn_;
  GenStats stats{};
  s.read(prompt,stats,{},{});
  assert(cache.parked.size()==1&&cache.parked[0].root&&cache.parked[0].root_hits==0);
  for(int i=1;i<argc;++i){
   const long gap=std::stol(argv[i]);
   cache.clock+=gap-1;  // read advances the clock once
   s.read(prompt,stats,{},{});
   assert(cache.parked.size()==1);
   const auto& root=cache.parked[0];
   assert(stats.reused==514&&root.used==cache.clock);
   assert(root.root_hits==((i==1||gap>128)?1u:2u));
  }
  return 0;
 }
 for(int group=0;group<3;group++){
  Session s;s.turn_=248045;s.cache_->budget=20000;
  for(int k=0;k<3;k++){
   vector<int> v(651);
   for(auto& t:v)assert(cin>>t);
   assert(v[0]==248045&&v[1]==8678&&v[13]==248045&&v[634]==248045&&v[635]==846);
   GenStats stats{};
   s.read(v,stats,{},{});
   assert(stats.reused==((group<2&&k)?634:0));
   s.park();
  }
  int roots=0;
  for(auto& p:s.cache_->parked)if(p.root){assert(p.root_hits==2&&p.len==634);++roots;}
  assert(roots==(group<2?1:0));
 }
 puts("PASS Qwen tokenizer 651 with leading 13-token reasoning header, system/developer reuse=634, user-only no root");
 for(int n:{511,512,933,1024}){
  Session s;s.cache_->budget=20000;s.e_.v.assign(n,33);s.park();
  assert(s.cache_->parked.size()==size_t(n>=512));
 }
 for(int role:{ROLE_SYSTEM,ROLE_DEVELOPER,345}){
  Session s;auto& c=*s.cache_;c.budget=100000;
  vector<int> v(512,43);v[0]=s.turn_;v[1]=role;v.push_back(s.turn_);v.push_back(99);v.push_back(1);
  GenStats stats{};
  for(int k=0;k<3;k++){
   v[513]=99+k;s.read(v,stats,{},{});
   assert(s.e_.v==vector<int>(v.begin(),v.end()-1));
   if(k&&role!=345)assert(stats.reused==512);
   s.park();
  }
  if(role==345){for(auto& p:c.parked)assert(!p.root);continue;}
  assert(c.parked[0].root&&c.parked[0].root_hits==2);
  for(auto& p:c.parked)if(!p.root)p.used=c.clock+1;
  c.budget=4096;s.evict(0);assert(c.parked.front().root&&s.bytes_held()<=4096);
  const auto before=c.evictions;
  s.evict(4097-s.bytes_held());
  assert(c.evictions==before+1 && c.parked.front().root && c.parked.size()>=2);
  auto pair=c.parked;pair.push_back(pair.at(1));
  pair[1]=pair[0];pair[1].used++;
  assert(prefix_policy::victim(pair,c.clock+1,4096)==0);
  assert(prefix_policy::victim(pair,c.clock+1,8192)==2);
  c.clock+=129;assert(prefix_policy::victim(c.parked,c.clock,c.budget)==0);
  c.clock-=129;assert(prefix_policy::victim(c.parked,c.clock,4095)==0);
  v[200]=7;s.read(v,stats,{},{});assert(stats.reused==0);
  c.budget=1;s.evict(0);assert(c.parked.empty());
 }
 puts("PASS actual Session::read/park/evict with simulated KV: 511/512/933/1024, role separation, reuse, pressure, aging, cap, different prefix, no pin");
}
