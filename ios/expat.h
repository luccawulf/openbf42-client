// SPDX-License-Identifier: GPL-3.0-or-later
// The iOS SDK has no expat, so this offers the few calls that src/bfv_growth_config.cpp
// makes, on top of libxml2, which iOS includes. Tested by tests/growth_xml.cpp.
#pragma once
#include <libxml/parser.h>
#include <libxml/xmlerror.h>

struct XML_ParserStruct {
    xmlParserCtxtPtr context=nullptr;
    void* user=nullptr;
    void (*start)(void*,const char*,const char**)=nullptr;
    void (*end)(void*,const char*)=nullptr;
    void (*doctype)(void*,const char*,const char*,const char*,int)=nullptr;
};
typedef XML_ParserStruct* XML_Parser;
typedef unsigned char XML_Bool;
#define XML_TRUE XML_Bool(1)
#define XML_FALSE XML_Bool(0)
enum XML_Status {XML_STATUS_ERROR=0,XML_STATUS_OK=1};

inline XML_Parser XML_ParserCreate(const char*) {
    auto* parser=new XML_ParserStruct;
    xmlSAXHandler calls{}; // the older interface: plain names and attributes
    calls.startElement=[](void* self,const xmlChar* name,const xmlChar** attributes){
        auto& p=*static_cast<XML_ParserStruct*>(self);
        const char* none[]={nullptr};
        if(p.start)p.start(p.user,reinterpret_cast<const char*>(name),attributes?reinterpret_cast<const char**>(attributes):none);
    };
    calls.endElement=[](void* self,const xmlChar* name){
        auto& p=*static_cast<XML_ParserStruct*>(self);
        if(p.end)p.end(p.user,reinterpret_cast<const char*>(name));
    };
    calls.internalSubset=[](void* self,const xmlChar* name,const xmlChar*,const xmlChar*){
        auto& p=*static_cast<XML_ParserStruct*>(self);
        if(p.doctype)p.doctype(p.user,reinterpret_cast<const char*>(name),nullptr,nullptr,0);
    };
    parser->context=xmlCreatePushParserCtxt(&calls,parser,nullptr,0,nullptr);
    if(!parser->context){delete parser;return nullptr;}
    // NOENT gives "&amp;" in an attribute as "&". Document types, and so other entities, are refused by the caller.
    xmlCtxtUseOptions(parser->context,XML_PARSE_NOENT|XML_PARSE_NONET|XML_PARSE_NOERROR|XML_PARSE_NOWARNING);
    return parser;
}
inline void XML_ParserFree(XML_Parser parser) {
    if(!parser)return;
    if(parser->context->myDoc)xmlFreeDoc(parser->context->myDoc);
    xmlFreeParserCtxt(parser->context);delete parser;
}
inline void XML_SetUserData(XML_Parser parser,void* user) { parser->user=user; }
inline void XML_SetElementHandler(XML_Parser parser,void (*start)(void*,const char*,const char**),void (*end)(void*,const char*)) {
    parser->start=start;parser->end=end;
}
inline void XML_SetStartDoctypeDeclHandler(XML_Parser parser,void (*doctype)(void*,const char*,const char*,const char*,int)) { parser->doctype=doctype; }
inline XML_Status XML_StopParser(XML_Parser parser,XML_Bool) { xmlStopParser(parser->context);return XML_STATUS_OK; }
inline XML_Status XML_Parse(XML_Parser parser,const char* text,int length,int last) {
    return xmlParseChunk(parser->context,text,length,last)==0?XML_STATUS_OK:XML_STATUS_ERROR;
}
inline int XML_GetErrorCode(XML_Parser parser) { return parser->context->errNo; }
inline const char* XML_ErrorString(int) { return "the text is not well-formed"; }
inline unsigned long XML_GetCurrentLineNumber(XML_Parser parser) {
    return parser->context->input?(unsigned long)parser->context->input->line:0;
}
