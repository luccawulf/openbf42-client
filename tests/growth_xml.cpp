// SPDX-License-Identifier: GPL-3.0-or-later
// Reads a small growth description, once with the real expat and once with the iOS
// stand-in in ios/expat.h. Both must give the same answers.
//   clang++ -std=c++17 -Isrc tests/growth_xml.cpp -lexpat
//   clang++ -std=c++17 -Iios -Isrc -I"$(xcrun --show-sdk-path)/usr/include/libxml2" tests/growth_xml.cpp -lxml2
#include "../src/bfv_growth_config.cpp"
#include <cctype>
#include <cstdlib>
#include <iostream>

#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED: " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)

static bf::BfvGrowthConfig read(const std::string& xml,const std::string& layer="overGrowth"){
    return bf::readBfvGrowthConfig(bf::Bytes(xml.begin(),xml.end()),layer);
}
static std::string problem(const std::string& xml){
    try{read(xml);}catch(const std::exception& e){return e.what();}
    return "";
}
static std::string page(const std::string& inside,const std::string& before="<?xml version=\"1.0\"?>\n"){
    return before+"<WRAPPER_TREE>\n<overGrowth ViewDistance=\"350\" note=\"a &amp; b\">"+inside+"</overGrowth>\n</WRAPPER_TREE>\n";
}
int main(){
    const std::string material=bf::bfvGrowthMaterialNames[2];
    const auto type=[&](const std::string& probability){
        return "<materials><"+material+"><types><palm geometryName=\"Palm_M1\" probability=\""+probability+
            "\" scale=\"CRDuniform/0.5/1.5/false\"/><plain geometryName='fern'></plain></types></"+material+"></materials>";
    };
    const auto good=read(page(type("0.25")));
    CHECK(good.number("viewDistance",0)==350);CHECK(good.number("missing",7)==7);CHECK(good.properties.at("note")=="a & b");
    const auto& types=good.materials[2];CHECK(types.size()==2);
    CHECK(types[0].name=="palm_m1");CHECK(types[0].probability==.25f);CHECK(types[0].minScale==.5f&&types[0].maxScale==1.5f&&types[0].uniformScale);
    CHECK(types[1].name=="fern");CHECK(types[1].probability==1);
    CHECK(problem(page("<empty/>")).empty()); // an element without attributes
    CHECK(!problem(page(type("lots"))).empty());
    CHECK(problem(page(type("lots")))=="Invalid BFV growth number"); // thrown inside the reader
    // The game reads a number from its leading digits, as atof does: Hue writes minRadiusDistToOthers="0`"
    // and Flaming Dart probability="0.2 ". Text with no number at the start is still refused.
    CHECK(read(page(type("1x"))).materials[2][0].probability==1);
    CHECK(read(page(type("0.2 "))).materials[2][0].probability==.2f);
    CHECK(read(page(type(" .5`"))).materials[2][0].probability==.5f);
    // Flaming Dart writes scale="CRDUniform//.8/1.2/false" and "CRDUniform/.6 /1.2/false": empty fields are
    // skipped, as strtok does, so these are still 0.8 to 1.2 and 0.6 to 1.2.
    const auto scaled=[&](const std::string& scale){
        return read(page("<materials><"+material+"><types><p geometryName=\"p\" scale=\""+scale+"\"/></types></"+material+"></materials>")).materials[2].at(0);
    };
    CHECK(scaled("CRDUniform//.8/1.2/false").minScale==.8f&&scaled("CRDUniform//.8/1.2/false").maxScale==1.2f);
    CHECK(scaled("CRDUniform/.6 /1.2/false").minScale==.6f&&scaled("CRDUniform/.6 /1.2/false").uniformScale);
    CHECK(problem(page("<materials><"+material+"><types><p geometryName=\"p\" scale=\"CRDUniform/1/false\"/></types></"+material+"></materials>"))
        =="Incomplete BFV growth distribution"); // a field really missing is still wrong
    // An element left open: closing tags pair with the open elements as the game reads them, so the
    // outermost one is what's left unclosed, at the end of the document.
    CHECK(problem(page("<open>")).find("Invalid BFV overGrowth XML")==0);
    CHECK(problem(page("","<!DOCTYPE WRAPPER_TREE [<!ENTITY x \"y\">]>\n")).find("Invalid BFV overGrowth XML")==0);
    CHECK(problem("").find("Invalid BFV overGrowth XML")==0);
    CHECK(problem("<WRAPPER_TREE></WRAPPER_TREE>")=="Missing BFV growth layer");
    CHECK(problem("<WRAPPER_TREE/><more/>").find("Invalid BFV overGrowth XML")==0);
    // Battlefield Vietnam's Operation Irving starts its overGrowth.wst with a space before the declaration,
    // which the game accepts; so do a byte-order mark and blank lines.
    CHECK(problem(page(type("0.25")," <?xml version=\"1.0\"?>\r\n")).empty());
    CHECK(problem(page(type("0.25"),"\xEF\xBB\xBF\r\n\t<?xml version=\"1.0\"?>\n")).empty());
    CHECK(read(page(type("0.25")," <?xml version=\"1.0\"?>\r\n")).materials[2].size()==2);
    // Khe Sanh, Lang Vei and Cedar Falls close an element with another's name (<wetDirt> ... </juicyGrass>).
    // The game takes any closing tag as closing the element that is open; so does the reader.
    const std::string slip="<materials><"+material+"><types><palm geometryName=\"Palm_M1\" probability=\"0.5\">"
        "</wrongName></types></somethingElse></materials>";
    CHECK(problem(page(slip)).empty());
    CHECK(read(page(slip)).materials[2].size()==1&&read(page(slip)).materials[2][0].probability==.5f);
    CHECK(problem(page("<a attr=\"x > y\"><b/></c>")).empty()); // a '>' inside a quoted value isn't a tag's end
    CHECK(problem(page("<!-- </nothing> --><a></b>")).empty()); // nor is a closing tag inside a comment
    CHECK(problem(page("</extra>")).find("Invalid BFV overGrowth XML")==0); // closing more than is open is still wrong
    std::cout<<"growth description tests passed\n";
}
