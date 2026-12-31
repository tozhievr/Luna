unsigned long kernel(unsigned long* a,long n){unsigned long s=0;for(long i=0;i<n;++i){s+=a[i]*a[i+1];}return s;}
