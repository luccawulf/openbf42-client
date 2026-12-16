// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "object_kit151.hpp"
#include "vehicle_part_networkable150.hpp"
namespace bf {
// Item and Kit use the same 16 x 0x30 ring and pose application. The two
// factories select different masks, integer encodings and minimum bit counts.
class ItemNetworkable237:public VehiclePartNetworkable150 {
    struct Sample {
        float time=0;
        std::array<float,3> position{};
        std::array<float,4> quaternion{0,0,0,1};
        int32_t owner=-1;
        int32_t type=-1;
        bool enabled=true;
        int32_t team=-1;
    };
    using Ring=std::array<Sample,16>;
    static_assert(sizeof(Ring)==0x300);
    FreeCameraNetworkMemory& memory_;
    ObjectKitItem151& item_;
    const ObjectItemTemplate151& definition_;
    uint8_t* allocation_;
    Ring* samples_=nullptr;
    simd::float4x4 restPose_=matrix_identity_float4x4; // the pose before a pickup, restored on release (0.20.1)
    unsigned read(net::NetworkBitReader&,Sample&)const;
protected:
    ItemNetworkable237(FreeCameraNetworkMemory&,ObjectNode&,ObjectKitItem151&,const ObjectItemTemplate151&);
    bool initialize(const std::string&,const ObjectFreeCameraNetworkServices&);
    virtual unsigned maskWidth()const{return 5;}
public:
    static constexpr uint32_t classId=0x985d;
    ~ItemNetworkable237();
    ItemNetworkable237(const ItemNetworkable237&)=delete;
    static std::unique_ptr<ItemNetworkable237> attach(ObjectNode&,const std::string&,
        const ObjectFreeCameraNetworkServices&,ObjectKitItem151&,const ObjectItemTemplate151&);
    const ObjectKitItem151& item()const{return item_;}
    uint32_t minimumNetworkBitSize()const override{return 6;}
    std::optional<size_t> independentCorrectionHalfwords()const override{return 0;}
    void validate(net::NetworkBitReader&)const override;
    void receive(net::NetworkBitReader&,float time,bool initial)override;
    void predict(float,uint32_t,uint32_t)override{} // Item 0x6dd68 and Kit 0x6e978.
};
class KitNetworkable152 final:public ItemNetworkable237 {
    using ItemNetworkable237::ItemNetworkable237;
    unsigned maskWidth()const override{return 4;}
public:
    static constexpr uint32_t classId=0x985e;
    static std::unique_ptr<KitNetworkable152> attach(ObjectNode&,const std::string&,
        const ObjectFreeCameraNetworkServices&,ObjectKitItem151&,const ObjectKitTemplate151&);
    uint32_t minimumNetworkBitSize()const override{return 8;}
};
}
