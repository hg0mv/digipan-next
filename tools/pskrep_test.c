#include "pskrep.h"
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <stdlib.h>
int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "q")) {          /* query test */
        pskrep_hit h[50]; char err[100]; int n = pskrep_heard("HG0MV", 60, "", h, 50, err, sizeof err);
        printf("n=%d %s\n", n, n < 0 ? err : ""); for (int i = 0; i < n; i++) printf("%s %s %.0f %ld %d %s\n", h[i].receiver, h[i].locator, h[i].freq_hz, (long)h[i].t, h[i].snr, h[i].mode);
        double a, b, c, d; pskrep_loc_ll("JN97", &a, &b); pskrep_loc_ll("FN31pr", &c, &d); printf("JN97->FN31pr %.0f km\n", pskrep_dist_km(a, b, c, d));
        return 0;
    }
    pskrep *r = pskrep_new("DigiPan Next 0.5 test"); pskrep_set_station(r, "hg0mv", "jn97", "dipole");
    pskrep_set_enabled(r, 1);
    printf("add1=%d add2(dupe)=%d\n", pskrep_spot_add(r, "DL1ABC", 14070750, -7, "PSK31"), pskrep_spot_add(r, "dl1abc", 14070750, -7, "PSK31"));
    printf("add3=%d add4(bad)=%d\n", pskrep_spot_add(r, "OK1XYZ", 14070900, 3, "PSK31"), pskrep_spot_add(r, "!!", 14070900, 3, "PSK31"));
    sleep(argc > 1 ? atoi(argv[1]) : 100);
    int q, s; time_t t; char st[100]; pskrep_stats(r, &q, &s, &t, st, sizeof st); printf("queued=%d sent=%d status=%s\n", q, s, st);
    pskrep_free(r); return 0;
}
