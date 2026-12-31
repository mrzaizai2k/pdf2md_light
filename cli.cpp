#include "core.h"
#include <cstdio>
int main(int c,char**v){ std::string s; Result r=pdf_to_markdown(v[1],s,[](void*,int,int){return true;},0); fwrite(s.data(),1,s.size(),stdout); fprintf(stderr,"code %d pages %d scan %d fail %d tables %d garb %d\n",r.code,r.pages,r.scanned,r.failed,r.tables,r.garbled); }
