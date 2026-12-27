// UPnP: the task that has the router map the console's port. it searches for
// the router by SSDP, reads its description by HTTP, and asks its service for
// the mapping by SOAP
#ifndef XONLINE_UPNP_H
#define XONLINE_UPNP_H

#include <winbase.h>
#include <winsockx.h>
#include "xnet/timer.h"
#include "xonline/http.h"
#include "xonline/io_task.h"

#define XO_XML_ATTRIBUTES 5 // the most attributes that an element keeps

// no search got an answer of any use
#define XO_E_UPNP_NO_ROUTER ((HRESULT)0x80151917L)
// a request couldn't start, the mapping's POST got no answer, or the router's
// answer is of no use
#define XO_E_UPNP_FAILED ((HRESULT)0x80151918L)
// the socket or the description's GET failed
#define XO_E_UPNP_NETWORK ((HRESULT)0x80151919L)
// another client has the port. the task asks for others before it fails with
// XO_E_UPNP_FAILED, and so never returns this
#define XO_E_UPNP_PORT_IN_USE ((HRESULT)0x8015191aL)

// what the task waits for
enum XoUpnpState {
    XO_UPNP_START,
    XO_UPNP_SEARCHING, // a search's answer
    XO_UPNP_DESCRIBING, // the description's GET
    XO_UPNP_MAPPING, // the mapping's POST
    XO_UPNP_DONE = 99
};

struct XoUpnpTask {
    XONLINETASK_CONTEXT context;
    HRESULT result;
    XoUpnpState state;
    // how many searches ended without a router. from XO_UPNP_MAPPING on, how
    // many ports were refused as in use
    DWORD attempts;
    DWORD start_time; // GetTickCount at the start
    DWORD deadline; // the GetTickCount at which the current search ends
    XnEventTimer timer;
    SOCKET socket; // what the searches go out on
    DWORD gateway; // the router's address, in network order
    WORD port; // the port that the logon asked for
    WORD mapped_port; // the port that the task asks for now
    WORD description_port;
    WORD control_port;
    WSAOVERLAPPED overlapped;
    WSABUF receive_buffer;
    XoSocketTask receive_task;
    XoHttpMemoryPost http;
    BOOL ppp; // the service is a WANPPPConnection, not a WANIPConnection
    char description_path[0x80];
    char control_path[0x80];
    DWORD request_length;
    char request[0x600];
    DWORD response_length;
    char response[0x3000];
};

// an element that upnp_xml_parse read. its pointers lie in the parsed text
struct XoXmlElement {
    char *name;
    char *attribute_names[XO_XML_ATTRIBUTES];
    char *attribute_values[XO_XML_ATTRIBUTES];
    DWORD attribute_count;
    char *value;
};

// the elements upnp_xml_parse looks for, whose children go to a callback
struct XoXmlQuery {
    const char **path; // depth names, from the root
    DWORD depth;
    XoXmlElement *elements; // the current element's children
    DWORD capacity; // the most children to keep
    DWORD count;
    BOOL found; // the callback found what it looks for
};

struct XoUpnpParseResult {
    DWORD status; // a mapping answer's HTTP status
    // the text is a description, for the callback upnp_on_service. any other is
    // for upnp_on_mapping_answer
    BOOL is_description;
    char control_url[0x200]; // the service's, from a description
    HRESULT hr;
};

#endif
