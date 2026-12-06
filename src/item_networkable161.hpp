// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "item_network_sample.hpp"
#include "object_kit151.hpp"
#include "vehicle_part_networkable150.hpp"
namespace bf {
// dice.ref2.world.Networkable.Item, registered as class 0x985d with factory
// 0x4f2f20 in BF1942.exe 1.61. Online CTF flags (class 0x949a) use it (0.20.0).
class ItemNetworkable161 final:public VehiclePartNetworkable150 {
    using Ring=std::array<ItemNetworkSample,16>;
    static_assert(sizeof(Ring)==0x300);
    FreeCameraNetworkMemory& memory_;
    ObjectKitItem151& item_;
    uint8_t* allocation_;
    Ring* samples_=nullptr;
    simd::float4x4 restPose_{}; // the pose before a pickup, restored on release (0.20.1)
    ItemNetworkable161(FreeCameraNetworkMemory&,ObjectNode&,ObjectKitItem151&);
public:
    static constexpr uint32_t classId=0x985d;
    static constexpr uint32_t factoryAddress=0x4f2f20; // Windows 1.61; the Mac address is not known.
    ~ItemNetworkable161();
    ItemNetworkable161(const ItemNetworkable161&)=delete;
    static std::unique_ptr<ItemNetworkable161> attach(ObjectNode&,const std::string&,
        const ObjectFreeCameraNetworkServices&,ObjectKitItem151&);
    const ObjectKitItem151& item()const{return item_;}
    uint32_t minimumNetworkBitSize()const override{return 6;} // 0x7b3b20
    std::optional<size_t> independentCorrectionHalfwords()const override{return 0;}
    void validate(net::NetworkBitReader&)const override;
    void receive(net::NetworkBitReader&,float time,bool initial)override;
    void predict(float,uint32_t,uint32_t)override{} // FlagBodyInfo: PMNone
};
}
