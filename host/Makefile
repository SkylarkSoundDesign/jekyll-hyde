CC ?= cc
JH = ../app/jekyllhyde
SRC = $(JH)/mono101.c $(JH)/mono10.c $(JH)/jh_fx.c $(JH)/jh_presets.c $(JH)/jh_bridge.c $(JH)/jh_ui.c jh_host.c fm1_stub.c
CFLAGS = -DFM1_HOST_TEST -std=c11 -O2 -Wall -Wextra -Wdouble-promotion -Wconversion -Wno-sign-conversion \
         -ffp-contract=off -fno-fast-math -I../sdk/include -I../sdk/config -I../app -I../app/synth -I$(JH)
OUT = ../out

jh_host: $(SRC) $(JH)/*.h
	$(CC) $(CFLAGS) -o $@ $(SRC) -lm

run: jh_host
	mkdir -p $(OUT)
	./jh_host $(OUT)
	for f in $(OUT)/*.ppm; do sips -s format png "$$f" --out "$${f%.ppm}.png" >/dev/null && rm "$$f"; done

clean:
	rm -f jh_host

env_probe: env_probe.c $(JH)/mono101.c $(JH)/mono10.c $(JH)/*.h
	$(CC) $(CFLAGS) -o $@ env_probe.c $(JH)/mono101.c $(JH)/mono10.c -lm

probe: env_probe
	./env_probe

level_probe: level_probe.c $(JH)/*.c $(JH)/*.h
	$(CC) $(CFLAGS) -o $@ level_probe.c $(JH)/mono101.c $(JH)/mono10.c $(JH)/jh_fx.c $(JH)/jh_presets.c $(JH)/jh_bridge.c -lm

levels: level_probe
	./level_probe

osc_render: osc_render.c $(JH)/mono101.c $(JH)/mono10.c $(JH)/*.h
	$(CC) $(CFLAGS) -o $@ osc_render.c $(JH)/mono101.c $(JH)/mono10.c -lm

raw: osc_render
	mkdir -p $(OUT)/raw
	./osc_render $(OUT)/raw

jh_note: jh_note.c $(JH)/mono101.c $(JH)/*.h
	$(CC) $(CFLAGS) -o $@ jh_note.c $(JH)/mono101.c -lm

jh_note10: jh_note10.c $(JH)/mono10.c $(JH)/*.h
	$(CC) $(CFLAGS) -o $@ jh_note10.c $(JH)/mono10.c -lm

fx_probe: fx_probe.c $(JH)/*.c $(JH)/*.h
	$(CC) $(CFLAGS) -o $@ fx_probe.c $(JH)/mono101.c $(JH)/mono10.c $(JH)/jh_fx.c $(JH)/jh_presets.c $(JH)/jh_bridge.c -lm

fx: fx_probe
	mkdir -p $(OUT)/fx
	./fx_probe $(OUT)/fx

fx_cal: fx_cal.c $(JH)/jh_fx.c $(JH)/*.h
	$(CC) $(CFLAGS) -o $@ fx_cal.c $(JH)/jh_fx.c -lm

scene_import: scene_import.c $(JH)/jh_presets.c $(JH)/jh_fx.c $(JH)/*.h
	$(CC) $(CFLAGS) -DJH_NO_SCENES -o $@ scene_import.c $(JH)/jh_presets.c $(JH)/jh_fx.c -lm

voices_test: voices_test.c $(JH)/*.c $(JH)/*.h
	$(CC) $(CFLAGS) -o $@ voices_test.c $(JH)/mono101.c $(JH)/mono10.c $(JH)/jh_fx.c $(JH)/jh_presets.c -lm

voices: voices_test
	mkdir -p $(OUT)
	./voices_test $(OUT)
