.PHONY: all clean

all:
	$(MAKE) -C Base_servidor/cloudIst
	$(MAKE) -C client

clean:
	$(MAKE) -C Base_servidor/cloudIst clean
	$(MAKE) -C client clean 