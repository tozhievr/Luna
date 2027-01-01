unsigned long kernel(unsigned long* a,long n){unsigned long s=0;for(long i=0;i<n;++i){if(a[i]>s) s=a[i];}return s;}
