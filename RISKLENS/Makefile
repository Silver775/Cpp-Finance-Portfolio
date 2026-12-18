.PHONY: build check run serve clean

build:
	bash ./build.sh

check:
	bash ./check.sh

run:
	bash ./run.sh

serve: build
	./build/risklens serve --store output/risklens-store.json

clean:
	rm -rf build build-coverage
