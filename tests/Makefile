CXX=g++
CXXFLAGS=-std=c++20 -O1 -g -Wall -Wno-unused -Wno-misleading-indentation -Wno-multichar -Wno-parentheses
CORE=cparse kconst schema security world interp kapi io view
OBJ=$(addprefix ../build_lin/,$(addsuffix .o,$(CORE)))
../build_lin/dftest: $(OBJ) ../build_lin/test_main.o
	$(CXX) -o $@ $^
../build_lin/%.o: ../src/core/%.cpp ../src/core/*.h
	$(CXX) $(CXXFLAGS) -c $< -o $@
../build_lin/test_main.o: test_main.cpp ../src/core/*.h
	$(CXX) $(CXXFLAGS) -c $< -o $@
