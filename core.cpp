// PDF -> Markdown, built on MuPDF (AGPL-3.0)
extern "C" {
#include <mupdf/fitz.h>
}
#include "core.h"
#include <vector>
#include <algorithm>
#include <map>
#include <set>
#include <cmath>
#include <cstring>
using namespace std;

struct Ch { int c; float x0,x1,y0,y1,ox,oy,size; bool bold,horiz; int blk,line,idx; int tab; };
struct Edge { float a,b,p; };            // span a..b at position p
struct Page { vector<Ch> ch; vector<Edge> h,v; float w=0,hgt=0; bool image=false,failed=false; set<int> drop; };
struct Table { float x0,y0,x1,y1; vector<vector<string>> rows; };

static void put(string &s,int c){
	if(c==0xA0||c==0x2007||c==0x202F||c=='\t'||c=='\n'||c=='\r') c=' ';
	if(c==0xAD||c==0x200B||c==0xFEFF||c<32) return;
	char b[8]; int n=fz_runetochar(b,c); s.append(b,n);
}
static bool space(int c){ return c==' '||c==0xA0||c=='\t'||c==0x2007||c==0x202F||c==0x2002||c==0x2003||c==0x2009; }
static string trim(const string&s){
	string r; bool sp=false;
	for(char c:s){ if(c==' '){sp=true;continue;} if(sp&&!r.empty()) r+=' '; sp=false; r+=c; }
	return r;
}
static int ulen(const string&s){ int n=0; for(unsigned char c:s) if((c&0xC0)!=0x80) n++; return n; }
static bool numeric(const string&s){
	int d=0,o=0; for(unsigned char c:s){ if(c>='0'&&c<='9') d++; else if(!strchr(" .,-+()%/$",c)) o++; }
	return (d>0&&o<=d/2)||s=="-"||s=="–"||s=="—";
}

// ---------- path collector ----------
struct PathDev { fz_device super; Page *pg; };
struct Walk { fz_matrix m; vector<fz_point> p; bool curve; bool stroke; Page *pg; };
static void add_edge(Page*pg,fz_point a,fz_point b){
	float dx=fabsf(a.x-b.x),dy=fabsf(a.y-b.y);
	if(dy<=1.0f&&dx>=3) pg->h.push_back({min(a.x,b.x),max(a.x,b.x),(a.y+b.y)/2});
	else if(dx<=1.0f&&dy>=3) pg->v.push_back({min(a.y,b.y),max(a.y,b.y),(a.x+b.x)/2});
}
static void flush(Walk*w){
	if(w->p.size()>=2&&!w->curve){
		float x0=1e9,y0=1e9,x1=-1e9,y1=-1e9;
		for(auto&q:w->p){x0=min(x0,q.x);x1=max(x1,q.x);y0=min(y0,q.y);y1=max(y1,q.y);}
		if(!w->stroke){
			float W=x1-x0,H=y1-y0;
			if(H<=3&&W>=3) w->pg->h.push_back({x0,x1,(y0+y1)/2});
			else if(W<=3&&H>=3) w->pg->v.push_back({y0,y1,(x0+x1)/2});
			else if(w->p.size()<=5&&H>=6&&!(W>w->pg->w*.9f&&H>w->pg->hgt*.5f))
				for(size_t i=0;i<4;i++){ fz_point c[4]={{x0,y0},{x1,y0},{x1,y1},{x0,y1}}; add_edge(w->pg,c[i],c[(i+1)%4]); }
		} else for(size_t i=1;i<w->p.size();i++) add_edge(w->pg,w->p[i-1],w->p[i]);
	}
	w->p.clear(); w->curve=false;
}
static void w_move(fz_context*,void*a,float x,float y){Walk*w=(Walk*)a;flush(w);w->p.push_back(fz_transform_point_xy(x,y,w->m));}
static void w_line(fz_context*,void*a,float x,float y){Walk*w=(Walk*)a;w->p.push_back(fz_transform_point_xy(x,y,w->m));}
static void w_curve(fz_context*,void*a,float,float,float,float,float x,float y){Walk*w=(Walk*)a;w->curve=true;w->p.push_back(fz_transform_point_xy(x,y,w->m));}
static void w_close(fz_context*,void*a){Walk*w=(Walk*)a;if(!w->p.empty())w->p.push_back(w->p[0]);}
static void walk(fz_context*ctx,fz_device*d,const fz_path*path,fz_matrix m,bool stroke){
	static const fz_path_walker wk={w_move,w_line,w_curve,w_close};
	Walk*w=new Walk(); w->m=m;w->curve=false;w->stroke=stroke;w->pg=((PathDev*)d)->pg;
	fz_walk_path(ctx,path,&wk,w); flush(w); delete w;
}
static bool white(fz_context*ctx,fz_colorspace*cs,const float*col){
	float rgb[3]={0,0,0};
	if(cs&&col&&!fz_colorspace_is_indexed(ctx,cs)) fz_convert_color(ctx,cs,col,fz_device_rgb(ctx),rgb,NULL,fz_default_color_params);
	return rgb[0]>.99f&&rgb[1]>.99f&&rgb[2]>.99f;
}
static void d_fill(fz_context*ctx,fz_device*d,const fz_path*p,int,fz_matrix m,fz_colorspace*cs,const float*c,float al,fz_color_params){ if(al>0&&!white(ctx,cs,c)) walk(ctx,d,p,m,false); }
static void d_stroke(fz_context*ctx,fz_device*d,const fz_path*p,const fz_stroke_state*,fz_matrix m,fz_colorspace*cs,const float*c,float al,fz_color_params){ if(al>0&&!white(ctx,cs,c)) walk(ctx,d,p,m,true); }
static void d_image(fz_context*,fz_device*d,fz_image*,fz_matrix m,float,fz_color_params){
	Page*pg=((PathDev*)d)->pg; fz_rect r=fz_transform_rect(fz_unit_rect,m);
	if((r.x1-r.x0)*(r.y1-r.y0)>pg->w*pg->hgt*.25f) pg->image=true;
}
static void d_mask(fz_context*c,fz_device*d,fz_image*i,fz_matrix m,fz_colorspace*,const float*,float a,fz_color_params p){ d_image(c,d,i,m,a,p); }

static void collect(Page&pg,fz_stext_block*b,int&blk,int&line){
	for(;b;b=b->next){
		if(b->type==FZ_STEXT_BLOCK_STRUCT&&b->u.s.down){ collect(pg,b->u.s.down->first_block,blk,line); continue; }
		if(b->type!=FZ_STEXT_BLOCK_TEXT) continue;
		blk++;
		for(fz_stext_line*l=b->u.t.first_line;l;l=l->next){
			line++;
			bool hz=l->wmode==0&&l->dir.x>.98f;
			for(fz_stext_char*c=l->first_char;c;c=c->next){
				fz_rect r=fz_rect_from_quad(c->quad);
				float cx=(r.x0+r.x1)/2,cy=(r.y0+r.y1)/2;
				if(cx<-2||cy<-2||cx>pg.w+2||cy>pg.hgt+2) continue;
				pg.ch.push_back({c->c,r.x0,r.x1,r.y0,r.y1,c->origin.x,c->origin.y,c->size,(c->flags&FZ_STEXT_BOLD)!=0,hz,blk,line,(int)pg.ch.size(),-1});
			}
		}
	}
}
static void load(fz_context*ctx,fz_document*doc,int n,Page&out){
	fz_page*page=NULL; fz_display_list*dl=NULL; fz_stext_page*st=NULL; fz_device*dev=NULL;
	Page*pg=&out;
	fz_var(page);fz_var(dl);fz_var(st);fz_var(dev);
	fz_try(ctx){
		page=fz_load_page(ctx,doc,n);
		fz_rect b=fz_bound_page(ctx,page);
		fz_matrix m=fz_translate(-b.x0,-b.y0);
		pg->w=b.x1-b.x0; pg->hgt=b.y1-b.y0;
		dl=fz_new_display_list_from_page(ctx,page);
		fz_stext_options o; memset(&o,0,sizeof o); o.flags=FZ_STEXT_ACCURATE_BBOXES*0;
		fz_rect mb={0,0,pg->w,pg->hgt};
		st=fz_new_stext_page(ctx,mb);
		dev=fz_new_stext_device(ctx,st,&o);
		fz_run_display_list(ctx,dl,dev,m,fz_infinite_rect,NULL);
		fz_close_device(ctx,dev); fz_drop_device(ctx,dev); dev=NULL;
		int bl=0,li=0; collect(*pg,st->first_block,bl,li);
		PathDev*pd=(PathDev*)fz_new_device_of_size(ctx,sizeof(PathDev)); dev=&pd->super;
		pd->pg=pg; dev->fill_path=d_fill; dev->stroke_path=d_stroke; dev->fill_image=d_image; dev->fill_image_mask=d_mask;
		fz_run_display_list(ctx,dl,dev,m,fz_infinite_rect,NULL);
		fz_close_device(ctx,dev);
	}
	fz_always(ctx){ fz_drop_device(ctx,dev); fz_drop_stext_page(ctx,st); fz_drop_display_list(ctx,dl); fz_drop_page(ctx,page); }
	fz_catch(ctx){ fz_report_error(ctx); pg->failed=true; }
}

// ---------- text helpers ----------
struct TLine { float base,x0,x1,y0,y1,size; int bold,n; vector<int> c; string text; };
static string join(const Page&pg,vector<int> ids){
	stable_sort(ids.begin(),ids.end(),[&](int a,int b){return pg.ch[a].ox<pg.ch[b].ox;});
	string s; const Ch*prev=NULL;
	for(int i:ids){ const Ch&c=pg.ch[i];
		if(prev&&!space(c.c)&&!space(prev->c)&&c.x0-prev->x1>.25f*c.size) s+=' ';
		put(s,space(c.c)?' ':c.c); prev=&c; }
	return trim(s);
}
static vector<TLine> lines_of(const Page&pg,vector<int> ids){
	vector<TLine> L; 
	stable_sort(ids.begin(),ids.end(),[&](int a,int b){return pg.ch[a].oy<pg.ch[b].oy;});
	for(int i:ids){ const Ch&c=pg.ch[i]; if(space(c.c)) continue;
		if(L.empty()||fabsf(L.back().base-c.oy)>.35f*max(c.size,L.back().size)) L.push_back({c.oy,1e9,-1e9,1e9,-1e9,0,0,0,{},""});
		TLine&l=L.back(); l.c.push_back(i); l.x0=min(l.x0,c.x0);l.x1=max(l.x1,c.x1);l.y0=min(l.y0,c.y0);l.y1=max(l.y1,c.y1);
		l.size=max(l.size,c.size); l.n++; l.bold+=c.bold; }
	for(int i:ids){ const Ch&c=pg.ch[i]; if(!space(c.c)) continue;
		for(auto&l:L) if(fabsf(l.base-c.oy)<=.35f*max(c.size,l.size)){ l.c.push_back(i); break; } }
	for(auto&l:L) l.text=join(pg,l.c);
	return L;
}
// a grouped number such as (1.234.567,89)%
static bool grouped(const string&t){ size_t i=0,n=t.size(); if(i<n&&t[i]=='(') i++; if(i<n&&t[i]=='-') i++;
	size_t d=0; while(i<n&&isdigit((unsigned char)t[i])){i++;d++;} if(d<1||d>3||i>=n||(t[i]!='.'&&t[i]!=',')) return false;
	char sep=t[i]; int g=0; while(i<n&&t[i]==sep){ i++; d=0; while(i<n&&isdigit((unsigned char)t[i])){i++;d++;} if(d!=3) return false; g++; }
	if(i<n&&(t[i]=='.'||t[i]==',')){ i++; d=0; while(i<n&&isdigit((unsigned char)t[i])){i++;d++;} if(!d) return false; }
	while(i<n&&(t[i]==')'||t[i]=='%')) i++; return g>0&&i==n; }
static bool glued(const string&s,const string&t){ if(s.empty()||t.empty()) return false; size_t k=s.rfind(' '); string a=k==string::npos?s:s.substr(k+1),b=t.substr(0,t.find(' '));
		bool glue=(b==")"||b=="%"||b==")%")&&isdigit((unsigned char)a.back()); if(!grouped(a)&&grouped(a+b)) glue=true; return glue; }
static void append(string&s,const string&t){ if(!s.empty()&&!t.empty()&&!glued(s,t)) s+=' '; s+=t; }
static string cell_text(const vector<TLine>&L){ string s; for(auto&l:L) append(s,l.text); return s; } // rejoins a number broken by a narrow cell
static void tidy(Table&t){
	size_t nc=0; for(auto&r:t.rows) nc=max(nc,r.size());
	for(auto&r:t.rows) r.resize(nc);
	for(size_t c=nc;c-->0;){ bool e=true; for(auto&r:t.rows) if(!r[c].empty()) e=false; if(e) for(auto&r:t.rows) r.erase(r.begin()+c); }
	t.rows.erase(remove_if(t.rows.begin(),t.rows.end(),[](vector<string>&r){for(auto&s:r)if(!s.empty())return false;return true;}),t.rows.end());
}

// ---------- tables with ruling lines ----------
static void merge(vector<Edge>&e){
	const float T=2.0f; sort(e.begin(),e.end(),[](const Edge&a,const Edge&b){return a.p<b.p;});
	vector<Edge> out; size_t i=0;
	while(i<e.size()){ size_t j=i+1; while(j<e.size()&&e[j].p-e[j-1].p<=T&&e[j].p-e[i].p<=2*T) j++;
		float p=0; for(size_t k=i;k<j;k++) p+=e[k].p; p/=j-i;
		sort(e.begin()+i,e.begin()+j,[](const Edge&a,const Edge&b){return a.a<b.a;});
		Edge c={e[i].a,e[i].b,p};
		for(size_t k=i+1;k<j;k++){ if(e[k].a<=c.b+T) c.b=max(c.b,e[k].b); else { out.push_back(c); c={e[k].a,e[k].b,p}; } }
		out.push_back(c); i=j; }
	e=out;
}
static int root(vector<int>&u,int i){ while(u[i]!=i) i=u[i]=u[u[i]]; return i; }
static void uniq(vector<float>&v){ sort(v.begin(),v.end()); vector<float> o; for(float x:v) if(o.empty()||x-o.back()>3) o.push_back(x); v=o; }

static void ruled(Page&pg,vector<Table>&T){
	if(pg.h.size()+pg.v.size()>60000) return;
	merge(pg.h); merge(pg.v);
	auto&H=pg.h; auto&V=pg.v; int nh=H.size(),n=nh+V.size(); const float t=3;
	vector<int> u(n); for(int i=0;i<n;i++) u[i]=i;
	for(int i=0;i<nh;i++) for(size_t j=0;j<V.size();j++)
		if(V[j].p>=H[i].a-t&&V[j].p<=H[i].b+t&&H[i].p>=V[j].a-t&&H[i].p<=V[j].b+t) u[root(u,i)]=root(u,nh+j);
	map<int,pair<vector<Edge>,vector<Edge>>> G;
	for(int i=0;i<n;i++){ auto&g=G[root(u,i)]; if(i<nh) g.first.push_back(H[i]); else g.second.push_back(V[i-nh]); }
	vector<pair<float,pair<vector<Edge>,vector<Edge>>>> comps;
	for(auto&g:G){ auto&c=g.second; if(c.first.size()<2||c.second.empty()) continue;
		float y0=1e9,y1=-1e9,x0=1e9,x1=-1e9; for(auto&e:c.first){x0=min(x0,e.a);x1=max(x1,e.b);y0=min(y0,e.p);y1=max(y1,e.p);}
		comps.push_back({(x1-x0)*(y1-y0),c}); }
	sort(comps.begin(),comps.end(),[](auto&a,auto&b){return a.first<b.first;}); // nested tables first
	for(auto&cp:comps){
		auto&h=cp.second.first; auto&v=cp.second.second;
		vector<float> xs,ys; float ha=1e9,hb=-1e9,va=1e9,vb=-1e9;
		for(auto&e:v){xs.push_back(e.p);va=min(va,e.a);vb=max(vb,e.b);} for(auto&e:h){ys.push_back(e.p);ha=min(ha,e.a);hb=max(hb,e.b);}
		float mnx=*min_element(xs.begin(),xs.end()),mxx=*max_element(xs.begin(),xs.end()),mny=*min_element(ys.begin(),ys.end()),mxy=*max_element(ys.begin(),ys.end());
		if(ha<mnx-8) xs.push_back(ha); if(hb>mxx+8) xs.push_back(hb);
		if(va<mny-8) ys.push_back(va); if(vb>mxy+8) ys.push_back(vb);
		uniq(xs);uniq(ys);
		int nx=xs.size()-1,ny=ys.size()-1; if(nx<2||ny<1||(long)nx*ny>20000) continue;
		auto hline=[&](int r,int c){ float m=(xs[c]+xs[c+1])/2; for(auto&e:h) if(fabsf(e.p-ys[r])<=t&&e.a<=m&&e.b>=m) return true; return false; };
		auto vline=[&](int r,int c){ float m=(ys[r]+ys[r+1])/2; for(auto&e:v) if(fabsf(e.p-xs[c])<=t&&e.a<=m&&e.b>=m) return true; return false; };
		vector<int> cu(nx*ny); for(int i=0;i<nx*ny;i++) cu[i]=i;
		for(int r=0;r<ny;r++) for(int c=0;c<nx;c++){
			if(c+1<nx&&!vline(r,c+1)){ int a=root(cu,r*nx+c),b=root(cu,r*nx+c+1); cu[max(a,b)]=min(a,b); }
			if(r+1<ny&&!hline(r+1,c)){ int a=root(cu,r*nx+c),b=root(cu,(r+1)*nx+c); cu[max(a,b)]=min(a,b); } }
		map<int,vector<int>> cells; vector<int> taken; 
		for(size_t i=0;i<pg.ch.size();i++){ Ch&c=pg.ch[i]; if(c.tab>=0) continue;
			float x=(c.x0+c.x1)/2,y=c.horiz?c.oy-.3f*c.size:(c.y0+c.y1)/2;
			if(x<xs[0]||x>xs[nx]||y<ys[0]||y>ys[ny]) continue;
			int cc=upper_bound(xs.begin(),xs.end(),x)-xs.begin()-1,rr=upper_bound(ys.begin(),ys.end(),y)-ys.begin()-1;
			cc=min(cc,nx-1);rr=min(rr,ny-1);
			cells[root(cu,rr*nx+cc)].push_back(i); taken.push_back(i); }
		set<int> all; for(int i=0;i<nx*ny;i++) all.insert(root(cu,i));
		int filled=0; map<int,vector<TLine>> CL; set<int> skip;
		for(auto&c:cells){ vector<int> hz,vt; for(int i:c.second) (pg.ch[i].horiz?hz:vt).push_back(i);
			auto L=lines_of(pg,hz);
			if(!vt.empty()){ string s; int pl=-1; for(int i:vt){ if(pl>=0&&pg.ch[i].line!=pl) s+=' '; pl=pg.ch[i].line; put(s,pg.ch[i].c);} s=trim(s); if(!s.empty()){ TLine l={pg.ch[vt[0]].oy,0,0,0,0,10,0,1,{},s}; L.push_back(l);} }
			if(L.size()>=4){ // big unruled area spanning columns: leave it to aligned()
				int r0=c.first/nx,c0=c.first%nx,w=0; for(int q=c0;q<nx;q++) if(cu[r0*nx+q]>=0&&root(cu,r0*nx+q)==c.first) w++;
				if(w>=2&&w*2>=nx){ for(int i:c.second) skip.insert(i); continue; } }
			if(!L.empty()){ filled++; CL[c.first]=L; } }
		if(!skip.empty()){ set<int> rw; for(int i:skip){ float y=pg.ch[i].oy-.3f*pg.ch[i].size; rw.insert(upper_bound(ys.begin(),ys.end(),y)-ys.begin()-1); }
			for(auto it=CL.begin();it!=CL.end();) if(rw.count(it->first/nx)&&it->second.size()>=3){ for(int i:cells[it->first]) skip.insert(i); filled--; it=CL.erase(it);} else ++it; }
		if(filled<2||all.size()<2||filled*6<(int)all.size()) continue;
		if(!skip.empty()){ taken.erase(remove_if(taken.begin(),taken.end(),[&](int i){return skip.count(i)>0;}),taken.end()); float yb=ys[0]; for(int i:taken) yb=max(yb,pg.ch[i].oy+2); ys[ny]=min(ys[ny],yb); }
		{ set<int> cols; for(auto&c:CL) cols.insert(c.first%nx); if(cols.size()<2) continue; }
		Table tb={xs[0],ys[0],xs[nx],ys[ny],{}};
		for(int r=0;r<ny;r++){
			vector<vector<TLine>> cl(nx); for(int c=0;c<nx;c++){ auto it=CL.find(r*nx+c); if(it!=CL.end()) cl[c]=it->second; }
			// several records in one ruled band (no horizontal rule between them)
			vector<float> base; int agree=0;
			for(auto&L:cl) if(L.size()>=3){ int k=0; for(auto&l:L) k+=numeric(l.text); if(k*10>=(int)L.size()*7&&L.size()>base.size()){ base.clear(); for(auto&l:L) base.push_back(l.base);} }
			if(!base.empty()) for(auto&L:cl) if(L.size()>=2){ int k=0; for(auto&l:L) for(float b:base) if(fabsf(b-l.base)<3){k++;break;} if(k>=(int)L.size()*.7f&&L.size()*2>=base.size()) agree++; }
			if(agree>=2){
				for(auto&L:cl) for(auto&l:L) if(l.base<base[0]-3){ base.insert(base.begin(),l.base); }
				for(size_t k=0;k<base.size();k++){ vector<string> row(nx);
					for(int c=0;c<nx;c++) for(auto&l:cl[c]){ size_t w=0; while(w+1<base.size()&&l.base>=base[w+1]-3) w++; if(w==k){ if(!row[c].empty()) row[c]+=' '; row[c]+=l.text; } }
					tb.rows.push_back(row); }
			} else { vector<string> row; for(auto&L:cl) row.push_back(cell_text(L)); tb.rows.push_back(row); }
		}
		tidy(tb); if(tb.rows.empty()||tb.rows[0].size()<2) continue;
		for(int i:taken) pg.ch[i].tab=T.size(); tb.y1=ys[ny];
		T.push_back(tb);
	}
}

// ---------- tables without vertical rules: aligned columns ----------
struct Seg { float x0,x1; vector<int> c; string s; };
struct Row { float base,size; vector<Seg> g; };
static vector<Row> vrows(const Page&pg){
	vector<int> ids; for(size_t i=0;i<pg.ch.size();i++) if(pg.ch[i].tab<0&&pg.ch[i].horiz) ids.push_back(i);
	vector<Row> R;
	for(auto&l:lines_of(pg,ids)){ Row r={l.base,l.size,{}}; vector<int> c; for(int i:l.c) if(!space(pg.ch[i].c)) c.push_back(i);
		stable_sort(c.begin(),c.end(),[&](int a,int b){return pg.ch[a].ox<pg.ch[b].ox;});
		vector<int> sp; for(int i:l.c) if(space(pg.ch[i].c)) sp.push_back(i);
		for(int i:c){ const Ch&q=pg.ch[i]; if(r.g.empty()||q.x0-r.g.back().x1>1.0f*min(q.size,l.size)) r.g.push_back({q.x0,q.x1,{},""});
			r.g.back().c.push_back(i); r.g.back().x1=max(r.g.back().x1,q.x1); }
		for(int i:sp) for(auto&g:r.g) if(pg.ch[i].ox>=g.x0&&pg.ch[i].ox<=g.x1){ g.c.push_back(i); break; }
		for(auto&g:r.g) g.s=join(pg,g.c);
		R.push_back(r); }
	return R;
}
static bool marker(const string&s){ // bullet or list number
	int n=ulen(s); if(n>5) return false; if(n==1&&!isalnum((unsigned char)s[0])) return true;
	char e=s.back(); return e=='.'||e==')'||e==':';
}
static void aligned(Page&pg,vector<Table>&T){
	vector<Row> R=vrows(pg); size_t i=0;
	while(i<R.size()){
		if(R[i].g.size()<2){i++;continue;}
		size_t j=i+1,last=i; float pd=0;
		float lo=R[i].g[0].x0,hi=R[i].g.back().x1;
		for(;j<R.size();j++){
			float d=R[j].base-R[j-1].base,s=max(R[j].size,R[j-1].size);
			if(d>max(2.4f*s,1.6f*pd)||(pd>0&&d>1.9f*pd&&d>2*s)) break;
			bool blocked=false; for(auto&t:T) if(t.y0>R[j-1].base-1&&t.y1<R[j].base+1) blocked=true;
			if(blocked) break;
			if(R[j].g.size()>=2){ last=j; lo=min(lo,R[j].g[0].x0);hi=max(hi,R[j].g.back().x1); }
			else if(j-last>2||R[j].g[0].x1>hi+10||R[j].g[0].x0<lo-10||R[j].g[0].x1-R[j].g[0].x0>.75f*(hi-lo)) break;
			pd=pd>0?max(pd,d):d;
		}
		size_t e=last+1,next=e; vector<int> multi; for(size_t k=i;k<e;k++) if(R[k].g.size()>=2) multi.push_back(k);
		// white gaps shared by the rows
		struct Iv{float a,b;}; vector<pair<float,int>> ev;
		for(int k:multi) for(auto&g:R[k].g){ ev.push_back({g.x0,1}); ev.push_back({g.x1,-1}); }
		sort(ev.begin(),ev.end(),[](auto&a,auto&b){return a.first<b.first||(a.first==b.first&&a.second>b.second);});
		int tol=multi.size()>=5?max<int>(1,multi.size()/8):0; // headers may span columns
		vector<Iv> cols; int cov=0; bool in=false;
		for(auto&q:ev){ cov+=q.second; if(!in&&cov>tol){cols.push_back({q.first,q.first});in=true;} else if(in&&cov<=tol){cols.back().b=q.first;in=false;} }
		for(size_t k=1;k<cols.size();) if(cols[k].a-cols[k-1].b<2){cols[k-1].b=cols[k].b;cols.erase(cols.begin()+k);} else k++;
		for(int k:multi) for(auto&g:R[k].g){ bool hit=false; for(auto&c:cols) if(g.x0<c.b&&g.x1>c.a) hit=true; if(!hit) cols.push_back({g.x0,g.x1}); }
		sort(cols.begin(),cols.end(),[](const Iv&a,const Iv&b){return a.a<b.a;});
		size_t nc=cols.size(); bool ok=nc>=2&&multi.size()>=2;
		Table tb={lo,R[i].base-R[i].size,hi,R[e-1].base+2,{}}; int nnum=0,cnt=0,wide=0,coll=0;
		if(ok){ vector<float> len(nc),cn(nc); int mk=0;
			for(size_t k=i;k<e;k++){ vector<string> row(nc); vector<int> fl(nc);
				for(auto&g:R[k].g){ size_t b=0; float best=-1e9; for(size_t c=0;c<nc;c++){ float o=min(g.x1,cols[c].b)-max(g.x0,cols[c].a);
						if(R[k].g.size()==1&&o>0){b=c;break;} if(o>best+.01f){best=o;b=c;} }
					if(fl[b]++) coll++; if(!row[b].empty()) row[b]+=' '; row[b]+=g.s; len[b]+=ulen(g.s);cn[b]++;cnt++; nnum+=numeric(g.s); }
				if(marker(row[0])) mk++; tb.rows.push_back(row); }
			for(size_t c=0;c<nc;c++) if(cn[c]&&len[c]/cn[c]>32) wide++;
			if(wide>=2||(nc==2&&mk*10>=(int)tb.rows.size()*6)) ok=false;
			if(multi.size()==2&&!(nc>=3&&nnum*2>=cnt)) ok=false;
			if(multi.size()<4&&nnum*4<cnt&&nc<3) ok=false;
			if(coll*5>cnt) ok=false;
			if((int)multi.size()*nc>2*cnt+2) ok=false; // too sparse
		}
		if(ok){ for(size_t k=i;k<e;k++) for(auto&g:R[k].g) for(int c:g.c) pg.ch[c].tab=T.size(); tidy(tb); T.push_back(tb); }
		i=ok?next:max(next,i+1);
	}
}

// ---------- output ----------
static string esc(const string&s,bool cell){ string r; for(size_t i=0;i<s.size();i++){ char c=s[i];
	if((cell&&c=='|')||c=='*'||c=='\\'||(c=='<'&&i+1<s.size()&&(isalpha((unsigned char)s[i+1])||s[i+1]=='/'))) r+='\\'; r+=c; }
	if(!cell&&!r.empty()&&(r[0]=='#'||r[0]=='>'||r[0]=='+')) r="\\"+r; return r; }
static string bullet(const string&s,bool&is){
	static const char*B[]={"\xE2\x80\xA2","\xE2\x96\xAA","\xE2\x97\x8F","\xE2\x97\xA6","\xE2\x96\xA0","\xE2\x9E\xA2","\xE2\x9D\x96","\xE2\x9C\x93","\xC2\xB7","\xE2\x80\xA3","\xE2\x97\x8B","\xE2\x96\xA1","\xEF\x82\xB7","\xEF\x82\xA7","\xEF\x83\x98","\xEF\x83\xBC","\xEF\x81\xB6","\xEF\x80\xAD",NULL}; is=false;
	for(int i=0;B[i];i++){ size_t n=strlen(B[i]); if(s.compare(0,n,B[i])==0&&s.size()>n){is=true;return trim(s.substr(n));} }
	if((s.compare(0,2,"- ")==0||s.compare(0,2,"+ ")==0)&&s.size()>2){is=true;return trim(s.substr(2));}
	if(s.compare(0,4,"– ")==0){is=true;return trim(s.substr(4));}
	return s; }
static bool numbered(const string&s){ size_t i=0; while(i<s.size()&&i<3&&isalnum((unsigned char)s[i])) i++; return i>0&&i+1<s.size()&&(s[i]=='.'||s[i]==')')&&s[i+1]==' '; }
static bool headword(const string&s){ static const char*W[]={"Chương ","CHƯƠNG ","Phần ","PHẦN ","Mục ","MỤC ","Điều ","ĐIỀU ","Phụ lục","PHỤ LỤC","Chapter ","Section ",NULL};
	for(int i=0;W[i];i++) if(!s.compare(0,strlen(W[i]),W[i])) return true;
	size_t i=0; while(i<s.size()&&(isdigit((unsigned char)s[i])||s[i]=='.'||strchr("IVX",s[i]))) i++; return i>1&&i<s.size()&&s[i]==' '; }

static float gutter(const Page&pg){
	map<int,pair<float,float>> L; for(auto&c:pg.ch) if(c.tab<0&&c.horiz&&!space(c.c)){ auto it=L.find(c.line); if(it==L.end()) L[c.line]={c.x0,c.x1}; else { it->second.first=min(it->second.first,c.x0); it->second.second=max(it->second.second,c.x1); } }
	float best=0; int bs=0;
	for(float x=pg.w*.35f;x<pg.w*.65f;x+=3){ int l=0,r=0,k=0; for(auto&q:L){ float w=q.second.second-q.second.first; if(q.second.second<=x){ if(w>pg.w*.2f) l++; } else if(q.second.first>=x){ if(w>pg.w*.2f) r++; } else k++; }
		int s=min(l,r); if(s>=8&&k*4<l+r&&s*2-k>bs){bs=s*2-k;best=x;} }
	return best;
}
struct El { float x0,y0,x1,y1; int kind; string s; float size; bool bold; int tab; };
struct Carry { bool on=false; float x0=0,x1=0; vector<string> head,last; size_t row=0; }; // table that ended the previous page
static string mdrow(const vector<string>&r){ string o="|"; for(auto&c:r) o+=" "+esc(c,true)+" |"; return o+"\n"; }
static void render(Page&pg,float body,const map<int,int>&lev,int&ntab,string&o,Carry&cy){
	for(auto&c:pg.ch) if(pg.drop.count(c.line)) c.tab=1<<30;
	vector<Table> T; ruled(pg,T); aligned(pg,T); ntab+=T.size();
	vector<El> E; vector<bool> done(T.size()); float gx=gutter(pg);
	if(gx>0) stable_sort(pg.ch.begin(),pg.ch.end(),[&](const Ch&a,const Ch&b){ return a.blk<b.blk; });
	auto emit=[&](int t){ if(t<(int)T.size()&&!done[t]){ done[t]=true; E.push_back({T[t].x0,T[t].y0,T[t].x1,T[t].y1,1,"",0,false,t}); } };
	for(size_t i=0;i<pg.ch.size();){
		size_t j=i; vector<int> hz,vt; 
		while(j<pg.ch.size()&&pg.ch[j].blk==pg.ch[i].blk){ Ch&c=pg.ch[j]; if(c.tab>=0) emit(c.tab); else (c.horiz?hz:vt).push_back(j); j++; }
		i=j;
		if(!vt.empty()){ string s; int pl=-1; for(int k:vt){ if(pl>=0&&pl!=pg.ch[k].line) s+=' '; pl=pg.ch[k].line; put(s,pg.ch[k].c);} s=trim(s); Ch&c=pg.ch[vt[0]]; if(!s.empty()) E.push_back({c.x0,c.y0,c.x1,c.y1,0,s,body,false,-1}); }
		vector<int> side[2]; if(gx>0){ map<int,pair<float,float>> ext; for(int k:hz) if(!space(pg.ch[k].c)){ auto&c=pg.ch[k]; auto it=ext.find(c.line); if(it==ext.end()) ext[c.line]={c.x0,c.x1}; else { it->second.first=min(it->second.first,c.x0);it->second.second=max(it->second.second,c.x1);} }
			for(int k:hz) side[ext[pg.ch[k].line].first>=gx].push_back(k); } else side[0]=hz;
		for(int sd=0;sd<2;sd++){ if(side[sd].empty()) continue; size_t E0=E.size();
		auto L=lines_of(pg,side[sd]); float bx0=1e9,bx1=-1e9; for(auto&l:L){bx0=min(bx0,l.x0);bx1=max(bx1,l.x1);}
		for(size_t k=0;k<L.size();k++){ auto&l=L[k]; if(l.text.empty()) continue; bool b; bullet(l.text,b); bool bold=l.bold*10>=l.n*8;
			bool nw=true;
			if(k&&E.size()>E0){ auto&p=L[k-1];
				bool shortp=p.x1<bx1-.15f*(bx1-bx0)&&l.x0<bx0+(bx1-bx0)*.15f&&p.x0<bx0+(bx1-bx0)*.15f; bool pb=p.bold*10>=p.n*8;
				nw=b||numbered(l.text)||fabsf(p.size-l.size)>.1f*l.size||pb!=bold||shortp||l.base-p.base>2.2f*l.size; 
				if(l.x0>p.x0+1.2f*l.size&&p.x1>bx1-2*l.size&&p.x0<bx0+2) nw=true;
				if(lev.count((int)lroundf(l.size*2))&&fabsf(p.size-l.size)<.6f&&!b&&!headword(l.text)&&l.base-p.base<2*l.size) nw=false; }
			if(nw) E.push_back({l.x0,l.y0,l.x1,l.y1,0,l.text,l.size,bold,-1});
			else { El&e=E.back(); e.s+=" "+l.text; e.x0=min(e.x0,l.x0);e.x1=max(e.x1,l.x1);e.y1=l.y1; } } }
	}
	stable_sort(E.begin(),E.end(),[](const El&a,const El&b){ return a.y0<b.y0-0.01f; });
	if(gx>0){ vector<El> o,rt; auto fl=[&]{ o.insert(o.end(),rt.begin(),rt.end()); rt.clear(); }; // left column, then right, between full-width items
		for(auto&e:E){ if(e.x0>=gx-2) rt.push_back(e); else { if(e.x1>gx+6) fl(); o.push_back(e); } } fl(); E=o; }
	bool first=true; Carry nc;
	for(auto&e:E){
		bool f=first; first=false; nc.on=false;
		if(e.kind==1){ auto&R=T[e.tab].rows; if(R.empty()) continue; float x0=T[e.tab].x0,x1=T[e.tab].x1;
			if(f&&cy.on&&R[0].size()==cy.head.size()&&fabsf(x0-cy.x0)<4&&fabsf(x1-cy.x1)<4){ // same table continues on this page
				size_t k=0; bool g=false; for(size_t c=0;c<R[0].size();c++) if(glued(cy.last[c],R[0][c])) g=true;
				if(g){ for(size_t c=0;c<R[0].size();c++) append(cy.last[c],R[0][c]); o.erase(cy.row); o+=mdrow(cy.last); k=1; }
				else { if(!o.empty()&&o.back()=='\n') o.pop_back(); if(R[0]==cy.head) k=1; }
				nc=cy; nc.on=true; ntab--;
				for(;k<R.size();k++){ nc.row=o.size(); nc.last=R[k]; o+=mdrow(R[k]); }
				o+="\n"; continue; }
			if(o.size()>1&&o.substr(o.size()-2)!="\n\n") o+="\n";
			for(size_t r=0;r<R.size();r++){ nc.row=o.size(); o+=mdrow(R[r]); if(!r){ o+="|"; for(size_t c=0;c<R[0].size();c++) o+=" --- |"; o+="\n"; } }
			nc.on=R.size()>1; nc.x0=x0;nc.x1=x1;nc.head=R[0];nc.last=R.back();
			o+="\n"; continue; }
		bool b; string s=bullet(e.s,b); auto it=lev.find((int)lroundf(e.size*2)); bool hasl=false; for(unsigned char c:s) if(isalpha(c)||c>=0x80) hasl=true;
		if(!b&&o.size()>1&&o[o.size()-1]=='\n'&&o[o.size()-2]!='\n') o+="\n";
		if(it!=lev.end()&&ulen(s)<200&&hasl&&!b) o+=string(it->second,'#')+" "+esc(s,false)+"\n\n";
		else if(b) o+="- "+esc(s,false)+"\n";
		else if(e.bold&&ulen(s)<150&&hasl) o+=headword(s)?"#### "+esc(s,false)+"\n\n":"**"+esc(s,false)+"**\n\n";
		else { if(o.size()>1&&o[o.size()-1]=='\n'&&o[o.size()-2]!='\n') o+="\n"; o+=esc(s,false)+"\n\n"; }
	}
	if(!o.empty()&&o.back()=='\n'&&(o.size()<2||o[o.size()-2]!='\n')) o+="\n";
	cy=nc;
}

// repeated running headers / footers and page numbers
static string sig(const string&s,int&groups,bool&letters){ string r; groups=0;letters=false; bool d=false; for(unsigned char c:s){ if(isdigit(c)){ if(!d){r+='#';groups++;} d=true; } else { d=false; r+=c; if(isalpha(c)||c>=0x80) letters=true; } } return r; }
static void running(vector<Page>&P,int total){
	if(P.size()<4) return; map<string,vector<pair<int,set<int>>>> M;
	for(size_t p=0;p<P.size();p++){ Page&pg=P[p]; vector<int> ids; for(size_t i=0;i<pg.ch.size();i++) if(pg.ch[i].horiz&&(pg.ch[i].oy<pg.hgt*.08f||pg.ch[i].oy>pg.hgt*.92f)) ids.push_back(i);
		for(auto&l:lines_of(pg,ids)){ int g;bool le; string s=sig(l.text,g,le); if(g>2||(!le&&(g!=1||l.n>6))) continue;
			if(!le){ int v=atoi(l.text.c_str()+strcspn(l.text.c_str(),"0123456789")); if(v<1||v>total+2000) continue; s="\x01"+to_string(v-(int)p); }
			set<int> ln; for(int i:l.c) if(!space(pg.ch[i].c)) ln.insert(pg.ch[i].line); M[(l.base<pg.hgt/2?"T":"B")+s].push_back({(int)p,ln}); } }
	for(auto&m:M) if(m.second.size()>=4&&m.second.size()*10>=P.size()*3) for(auto&q:m.second) P[q.first].drop.insert(q.second.begin(),q.second.end());
}

Result pdf_to_markdown(const char*path,string&out,ProgressFn fn,void*arg){
	Result R; fz_context*ctx=fz_new_context(NULL,NULL,48u<<20); if(!ctx){R.code=R_OPEN;return R;}
	fz_set_warning_callback(ctx,[](void*,const char*){},NULL); fz_set_error_callback(ctx,[](void*,const char*){},NULL);
	fz_document*doc=NULL; int n=0,code=0; fz_var(doc);fz_var(n);fz_var(code);
	fz_try(ctx){ fz_register_document_handlers(ctx); doc=fz_open_document(ctx,path); if(fz_needs_password(ctx,doc)) code=R_PASSWORD; else n=fz_count_pages(ctx,doc); }
	fz_catch(ctx){ fz_report_error(ctx); code=R_OPEN; }
	if(!code&&n<1) code=R_OPEN;
	if(!code){
		R.pages=n; const int CH=100; map<int,long> hist; // font sizes sampled first, pages handled in chunks to keep memory low
		Carry cy; vector<Page> P; long bad=0,tot=0; int step=max(1,n/60);
		for(int p=0;p<n;p+=step){ Page g; load(ctx,doc,p,g); for(auto&c:g.ch) if(!space(c.c)) hist[(int)lroundf(c.size*2)]++; if(!fn(arg,p*15/n,100)){code=R_CANCEL;break;} }
		int bodyk=20; long best=0; for(auto&h:hist) if(h.second>best){best=h.second;bodyk=h.first;}
		map<int,int> lev;
		for(int a=0;a<n&&!code;a+=CH){ int b=min(n,a+CH); P.clear(); P.resize(b-a);
			for(int p=a;p<b&&!code;p++){ load(ctx,doc,p,P[p-a]); if(!fn(arg,15+p*80/n,100)) code=R_CANCEL; }
			if(code) break; running(P,n);
			for(auto&pg:P) for(auto&c:pg.ch) if(!space(c.c)) { int k=(int)lroundf(c.size*2); if(!hist.count(k)) hist[k]=1; }
			vector<int> big; for(auto&h:hist) if(h.first>=bodyk*1.15f) big.push_back(h.first); sort(big.rbegin(),big.rend());
			lev.clear(); int lv=0; float prev=1e9; for(int s:big){ if(s<prev*.93f){lv++;prev=s;} lev[s]=min(lv,4); }
			for(int p=a;p<b;p++){ Page&pg=P[p-a]; int k=0; for(auto&c:pg.ch) if(!space(c.c)){k++;tot++;if(c.c==0xFFFD) bad++;}
				if(pg.failed){ R.failed++; out+="> [Trang "+to_string(p+1)+": bị lỗi, có thể thiếu nội dung]\n\n"; }
				if(k<10&&pg.image){ cy.on=false; R.scanned++; out+="> [Trang "+to_string(p+1)+": là ảnh scan, không lấy được chữ]\n\n"; }
				if(pg.failed) cy.on=false; render(pg,bodyk/2.f,lev,R.tables,out,cy); if(!fn(arg,95+p*5/n,100)){code=R_CANCEL;break;} }
		}
		R.garbled=tot&&bad*20>tot; if(!code&&tot<10) code=R_SCAN;
	}
	R.code=code; fz_drop_document(ctx,doc); fz_drop_context(ctx);
	while(out.size()>1&&out[out.size()-1]=='\n'&&out[out.size()-2]=='\n') out.pop_back();
	return R;
}
