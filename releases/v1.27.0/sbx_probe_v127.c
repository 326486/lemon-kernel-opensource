#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <sys/resource.h>
static volatile unsigned char sink;
int main(int argc,char**argv){
  if(argc<2) return 2;
  if(!strcmp(argv[1],"socket")){
    errno=0; int fd=socket(AF_INET,SOCK_STREAM,0);
    if(fd<0) printf("socket_fail errno=%d %s uid=%d\n",errno,strerror(errno),getuid());
    else printf("socket_ok fd=%d uid=%d\n",fd,getuid());
    return fd<0?1:0;
  }
  if(!strcmp(argv[1],"mem")){
    size_t mb = argc>2 ? (size_t)atoi(argv[2]) : 1024;
    if(mb<1) mb=1;
    size_t n=mb*1024UL*1024UL; errno=0; void*p=malloc(n);
    if(!p) printf("malloc_fail size=%zu errno=%d %s\n",n,errno,strerror(errno));
    else {
      memset(p,0x5a,n); sink=((volatile unsigned char*)p)[n-1];
      printf("malloc_ok size=%zu touched=1\n",n);
    }
    return p?0:1;
  }
  if(!strcmp(argv[1],"fork")){
    int ok=0,last=0; pid_t kids[64]; int nk=0;
    for(int i=0;i<40;i++){
      pid_t p=fork();
      if(p==0){ sleep(2); _exit(0); }
      if(p<0){ last=errno; break; }
      ok++; if(nk<64) kids[nk++]=p;
    }
    printf("fork_ok=%d errno=%d %s uid=%d\n",ok,last,last?strerror(last):"-",getuid());
    for(int i=0;i<nk;i++){ kill(kids[i],SIGKILL); waitpid(kids[i],NULL,0); }
    return ok>=40?0:1;
  }
  if(!strcmp(argv[1],"rlim")){
    struct rlimit r;
    getrlimit(RLIMIT_CPU,&r); printf("cpu=%llu ",(unsigned long long)r.rlim_cur);
    getrlimit(RLIMIT_AS,&r); printf("as_mb=%llu ",(unsigned long long)(r.rlim_cur>>20));
    getrlimit(RLIMIT_DATA,&r); printf("data_mb=%llu ",(unsigned long long)(r.rlim_cur>>20));
    getrlimit(RLIMIT_NPROC,&r); printf("nproc=%llu ",(unsigned long long)r.rlim_cur);
    getrlimit(RLIMIT_NOFILE,&r); printf("nofile=%llu ",(unsigned long long)r.rlim_cur);
    getrlimit(RLIMIT_FSIZE,&r); printf("fsize_mb=%llu\n",(unsigned long long)(r.rlim_cur>>20));
    return 0;
  }
  return 2;
}
