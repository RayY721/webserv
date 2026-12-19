NAME = webserv
DUMP = config_dump
REQUEST_DUMP = request_dump
ROUTER_TEST = router_test
STATIC_FILE_TEST = static_file_test
CGI_TEST = cgi_test
CGI_OUTPUT_TEST = cgi_output_test
MULTIPART_TEST = multipart_test

CXX = c++
CXXFLAGS = -Wall -Wextra -Werror -std=c++17 -Iinclude

CONFIG_SRCS = src/config/ConfigLexer.cpp src/config/ConfigParser.cpp
NETWORK_SRCS = src/network/Listener.cpp src/network/Client.cpp src/network/EventLoop.cpp src/network/ResponseWriter.cpp
HTTP_SRCS = src/http/RequestParser.cpp src/http/RequestHandler.cpp src/http/Router.cpp src/http/StaticFile.cpp src/http/Multipart.cpp
CGI_SRCS = src/cgi/CgiRunner.cpp src/cgi/CgiEnv.cpp src/cgi/CgiOutput.cpp
SRCS = main.cpp $(CONFIG_SRCS) $(NETWORK_SRCS) $(HTTP_SRCS) $(CGI_SRCS)
OBJS = $(SRCS:.cpp=.o)

DUMP_SRCS = tests/config_dump.cpp $(CONFIG_SRCS)
DUMP_OBJS = $(DUMP_SRCS:.cpp=.o)

REQUEST_DUMP_SRCS = tests/request_dump.cpp $(HTTP_SRCS) src/network/ResponseWriter.cpp
REQUEST_DUMP_OBJS = $(REQUEST_DUMP_SRCS:.cpp=.o)

ROUTER_TEST_SRCS = tests/router_test.cpp $(HTTP_SRCS) src/network/ResponseWriter.cpp
ROUTER_TEST_OBJS = $(ROUTER_TEST_SRCS:.cpp=.o)

STATIC_FILE_TEST_SRCS = tests/static_file_test.cpp $(HTTP_SRCS) src/network/ResponseWriter.cpp
STATIC_FILE_TEST_OBJS = $(STATIC_FILE_TEST_SRCS:.cpp=.o)

CGI_TEST_SRCS = tests/cgi_test.cpp $(CONFIG_SRCS) $(CGI_SRCS)
CGI_TEST_OBJS = $(CGI_TEST_SRCS:.cpp=.o)

CGI_OUTPUT_TEST_SRCS = tests/cgi_output_test.cpp src/cgi/CgiOutput.cpp
CGI_OUTPUT_TEST_OBJS = $(CGI_OUTPUT_TEST_SRCS:.cpp=.o)

MULTIPART_TEST_SRCS = tests/multipart_test.cpp src/http/Multipart.cpp
MULTIPART_TEST_OBJS = $(MULTIPART_TEST_SRCS:.cpp=.o)

ALL_OBJS = $(OBJS) $(DUMP_OBJS) $(REQUEST_DUMP_OBJS) $(ROUTER_TEST_OBJS) $(STATIC_FILE_TEST_OBJS) $(CGI_TEST_OBJS) $(CGI_OUTPUT_TEST_OBJS) $(MULTIPART_TEST_OBJS)
DEPS = $(ALL_OBJS:.o=.d)

all: $(NAME)

$(NAME): $(OBJS)
	$(CXX) $(CXXFLAGS) $(OBJS) -o $(NAME)

$(DUMP): $(DUMP_OBJS)
	$(CXX) $(CXXFLAGS) $(DUMP_OBJS) -o $(DUMP)

$(REQUEST_DUMP): $(REQUEST_DUMP_OBJS)
	$(CXX) $(CXXFLAGS) $(REQUEST_DUMP_OBJS) -o $(REQUEST_DUMP)

$(ROUTER_TEST): $(ROUTER_TEST_OBJS)
	$(CXX) $(CXXFLAGS) $(ROUTER_TEST_OBJS) -o $(ROUTER_TEST)

$(STATIC_FILE_TEST): $(STATIC_FILE_TEST_OBJS)
	$(CXX) $(CXXFLAGS) $(STATIC_FILE_TEST_OBJS) -o $(STATIC_FILE_TEST)

$(CGI_TEST): $(CGI_TEST_OBJS)
	$(CXX) $(CXXFLAGS) $(CGI_TEST_OBJS) -o $(CGI_TEST)

$(CGI_OUTPUT_TEST): $(CGI_OUTPUT_TEST_OBJS)
	$(CXX) $(CXXFLAGS) $(CGI_OUTPUT_TEST_OBJS) -o $(CGI_OUTPUT_TEST)

$(MULTIPART_TEST): $(MULTIPART_TEST_OBJS)
	$(CXX) $(CXXFLAGS) $(MULTIPART_TEST_OBJS) -o $(MULTIPART_TEST)

# -MMD writes a .d file next to each .o with the headers it includes, so a changed header rebuilds it.
# -MP keeps make working when a header is deleted or renamed.
%.o: %.cpp
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

clean:
	rm -f $(ALL_OBJS) $(DEPS)

fclean: clean
	rm -f $(NAME) $(DUMP) $(REQUEST_DUMP) $(ROUTER_TEST) $(STATIC_FILE_TEST) $(CGI_TEST) $(CGI_OUTPUT_TEST) $(MULTIPART_TEST)

re: fclean all

# The - ignores .d files that don't exist yet (first build).
-include $(DEPS)

.PHONY: all clean fclean re
