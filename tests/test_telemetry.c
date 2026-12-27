/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <assert.h>
#include <stdio.h>
#include "../src/processor.c"
enum { N=256 };
int main(void) {
    Processor *a=instantiate(NULL,48000,NULL,NULL),*b=instantiate(NULL,48000,NULL,NULL);
    assert(a&&b);
    float l[N],r[N],ol[2][N],orr[2][N],learn=0,mode=2,threshold=-30,fft=1024,lat[2];
    Processor *p[]={a,b};
    for(int j=0;j<2;j++){
        connect(p[j],P_IN_L,l);connect(p[j],P_IN_R,r);
        connect(p[j],P_OUT_L,ol[j]);connect(p[j],P_OUT_R,orr[j]);
        connect(p[j],P_LEARN,&learn);connect(p[j],P_DYN_MODE,&mode);
        connect(p[j],P_THRESHOLD,&threshold);connect(p[j],P_FFT_SIZE,&fft);
        connect(p[j],P_LATENCY,&lat[j]);activate(p[j]);
    }
    float stopped=0;
    int opened=0,reopened=0,renewed=0;
    for(int k=0;k<700;k++){
        if(k==5)learn=1;
        if(k==100)learn=0;
        if(k==10||k==120){atom_inc_u(&b->view.meter_viewers);atom_inc_u(&b->view.meter_epoch);}
        if(k==60){atom_dec_u(&b->view.meter_viewers);stopped=atom_load_f(&b->view.meter_in[0]);}
        if(k==200||k==620)atom_inc_u(&b->view.meter_epoch);
        for(int i=0;i<N;i++){
            int t=k*N+i;l[i]=.2f*sinf(t*.091f)+.05f*cosf(t*.31f);r[i]=.15f*cosf(t*.041f);
        }
        run(a,N);run(b,N);
        assert(!memcmp(ol[0],ol[1],sizeof ol[0])&&!memcmp(orr[0],orr[1],sizeof orr[0]));
        assert(lat[0]==lat[1]);
        assert(atom_load_i(&a->view.valid)==atom_load_i(&b->view.valid));
        assert(atom_load_i(&a->view.frames)==atom_load_i(&b->view.frames));
        assert(!a->meter_was_active&&atom_load_f(&a->view.meter_in[0])==-160);
        if(k>=60&&k<120){assert(!b->meter_was_active);assert(atom_load_f(&b->view.meter_in[0])==stopped);}
        if(k<10||(k>=580&&k<620))assert(!b->meter_was_active);
        if(k>=10&&k<60)opened|=b->meter_was_active;
        if(k>=120&&k<200)reopened|=b->meter_was_active;
        if(k>=620)renewed|=b->meter_was_active;
    }
    assert(opened&&reopened&&renewed);
    assert(atom_load_i(&a->view.valid)&&atom_load_i(&b->view.valid));
    free(a);free(b);
    puts("Laino: UI subscription, close, reopen, lease expiry, learning and identical audio verified");
    return 0;
}
