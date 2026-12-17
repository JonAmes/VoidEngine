// 001-wfc-prefab-bases: can a deterministic WFC + checker produce valid prefab bases?
// stdlib only, no engine code. Determinism: ordered containers, seeded LCG, scan-order ties.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <random>
#include <string>
#include <vector>
#include <chrono>

struct LCG { uint64_t s; uint64_t next(){ s = s*6364136223846793005ull + 1442695040888963407ull; return s>>33; } };

// Port kinds on tile edges. Two touching edges match iff kinds are equal.
// O = closed/outer wall, C = corridor pipe, H = hab port, P = power line, A = airlock outer.
enum Kind : int { O=0, C=1, H=2, P=3, A=4 };
struct Tile {
    const char* name; int edge[4]; int w;   // N E S W; weight
    bool room; int roomcls;                 // rooms: class 0 hab, 1 power, 2 airlock
    char glyph;
};
static std::vector<Tile> make_kit(bool include_airlock) {
    std::vector<Tile> t = {
        {"corr_x",   {C,C,C,C}, 3, false,0,'+'},
        {"corr_ns",  {C,O,C,O}, 2, false,0,'|'},
        {"corr_we",  {O,C,O,C}, 2, false,0,'-'},
        {"corr_en",  {C,C,O,O}, 2, false,0,'L'},
        {"corr_nw",  {C,O,O,C}, 2, false,0,'J'},
        {"hab_2p",   {H,O,H,O}, 3, true, 0,'H'},
        {"hab_4p",   {H,H,H,H}, 1, true, 0,'#'},
        {"power",    {P,O,O,O}, 2, true, 1,'P'},
        {"anchor_s", {O,O,C,O}, 2, false,0,'A'},
        {"anchor_n", {C,O,O,O}, 2, false,0,'A'},
    };
    if (include_airlock) t.push_back({"airlock", {A,O,O,A}, 2, true, 2,'X'}); // A mates only with A? no: see match rule
    return t;
}
// Match rule: kinds equal, EXCEPT A (airlock outer) which may sit against O at the site border.
static bool match(int a, int b) { if (a==b) return true; if (a==A&&b==O) return true; if (a==O&&b==A) return true; return false; }

struct Cell { std::vector<bool> ok; int ent; }; // ent = entropy proxy: count (log-sum skipped for spike)
int main(int argc, char** argv) {
    bool bad_kit = argc > 1 && !strcmp(argv[1], "--bad-kit");
    const int W = 14, H = 14;
    auto t0 = std::chrono::steady_clock::now();
    for (int attempt = 0; attempt < 12; ++attempt) {
        auto kit = make_kit(!bad_kit);
        int T = (int)kit.size();
        LCG rng{ 0x5eed42ull + (uint64_t)attempt };
        std::vector<Cell> g(W*H);
        for (auto& c : g) c.ok.assign(T, true);
        // initial prune from borders: outer edges must be O or A (airlock may border outside)
        for (int y=0;y<H;++y) for (int x=0;x<W;++x) {
            Cell& c=g[y*W+x];
            for (int i=0;i<T;++i) {
                if (y==0  && !(kit[i].edge[0]==O||kit[i].edge[0]==A)) c.ok[i]=false;
                if (y==H-1&& !(kit[i].edge[2]==O||kit[i].edge[2]==A)) c.ok[i]=false;
                if (x==W-1&& !(kit[i].edge[1]==O||kit[i].edge[1]==A)) c.ok[i]=false;
                if (x==0  && !(kit[i].edge[3]==O||kit[i].edge[3]==A)) c.ok[i]=false;
            }
        }
        auto first_set=[&](const Cell& c){ for(int i=0;i<T;++i) if(c.ok[i]) return i; return -1; };
        auto count=[&](const Cell& c){ int n=0; for(int i=0;i<T;++i) n+=c.ok[i]; return n; };
        auto propagate=[&](int idx)->bool{
            std::vector<int> stack{idx};
            while(!stack.empty()){
                int cur=stack.back(); stack.pop_back();
                int cx=cur%W, cy=cur/W;
                const int dx[4]={0,1,0,-1}, dy[4]={-1,0,1,0}, opp[4]={2,3,0,1};
                for(int d=0;d<4;++d){
                    int nx=cx+dx[d], ny=cy+dy[d];
                    if(nx<0||ny<0||nx>=W||ny>=H) continue;
                    int nidx=ny*W+nx;
                    bool changed=false;
                    for(int i=0;i<T;++i) if(g[nidx].ok[i]){
                        bool any=false;
                        for(int j=0;j<T;++j) if(g[cur].ok[j] && match(kit[j].edge[d], kit[i].edge[opp[d]])){ any=true; break; }
                        if(!any){ g[nidx].ok[i]=false; changed=true; }
                    }
                    if(changed){
                        int n=count(g[nidx]);
                        if(n==0) return false;
                        stack.push_back(nidx);
                    }
                }
            }
            return true;
        };
        bool dead=false;
        while(true){
            int best=-1, be=1<<30;
            for(int i=0;i<W*H;++i){ int n=count(g[i]); if(n>1 && n<be){be=n;best=i;} }
            if(best<0) break; // collapsed
            int n=count(g[best]);
            uint64_t pick = rng.next()% (uint64_t)n;
            for(int i=0;i<T;++i) if(g[best].ok[i]){ if(pick==0){ // collapse to i
                    for(int k=0;k<T;++k) g[best].ok[k]=(k==i); break; } --pick; }
            if(!propagate(best)){ dead=true; break; }
        }
        if(!dead){
            // ---- checker pass: connectivity from an airlock through matched ports; >=1 power, >=1 hab ----
            std::vector<int> sol(W*H); for(auto& c:g){ int f=first_set(c); if(f<0){dead=true;break;} sol[&c-g.data()]=f; }
            if(dead) continue;
            int airlock=-1, power=0, hab=0;
            for(int i=0;i<W*H;++i){ int t=sol[i]; if(kit[t].room){ if(kit[t].roomcls==1)power++; if(kit[t].roomcls==0)hab++; if(kit[t].roomcls==2&&airlock<0)airlock=i; } }
            bool conn=false;
            if(airlock>=0){
                std::vector<bool> vis(W*H,false); std::vector<int> st{airlock}; vis[airlock]=true;
                while(!st.empty()){ int cur=st.back(); st.pop_back();
                    int cx=cur%W,cy=cur/W;
                    const int dx[4]={0,1,0,-1}, dy[4]={-1,0,1,0}, opp[4]={2,3,0,1};
                    for(int d=0;d<4;++d){ int nx=cx+dx[d],ny=cy+dy[d];
                        if(nx<0||ny<0||nx>=W||ny>=H) continue;
                        int ni=ny*W+nx;
                        if(vis[ni]) continue;
                        if(match(kit[sol[cur]].edge[d], kit[sol[ni]].edge[opp[d]])){ vis[ni]=true; st.push_back(ni);} } }
                conn=true; std::string bad;
                for(int i=0;i<W*H;++i) if(kit[sol[i]].room && !vis[i]){ conn=false; bad=kit[sol[i]].name; break; }
            }
            bool ok = (airlock>=0) && (power>=1) && (hab>=2) && conn;
            auto t1 = std::chrono::steady_clock::now();
            double ms = std::chrono::duration<double,std::milli>(t1-t0).count();
            printf("attempt=%d checker=%s (airlock=%d power=%d hab=%d conn=%d)\n", attempt, ok?"PASS":"FAIL", airlock>=0, power, hab, conn);
            if(ok){
                for(int y=0;y<H;++y){ for(int x=0;x<W;++x) putchar(kit[sol[y*W+x]].glyph); putchar('\n'); }
                fprintf(stderr,"collapse+check took %.2f ms (attempts=%d)\n", ms, attempt+1);
                return 0;
            }
        }
        // contradiction or checker fail -> deterministic re-roll
    }
    fprintf(stderr,"EXHAUSTED re-rolls (bad kit? this is the checker biting — a SUCCESS for the checker)\n");
    return 1;
}