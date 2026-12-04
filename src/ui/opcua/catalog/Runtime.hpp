#pragma once
#include "../Limits.hpp"
#include "Model.hpp"
#include "Schema.hpp"
#include "Wire.hpp"
#include <open62541/server.h>

namespace ui::opcua::catalog
{
    inline constexpr auto MODEL_ENGINEERING_UNITS{ [] consteval {
        constexpr auto used{ used_units<Model>() };
        std::array<EngineeringUnit, used.size()> result{};
        for (std::size_t i{}; i < used.size(); ++i) {
            result[i] = engineering_unit_definition(used[i]);
        }
        return result;
    }() };
    class Runtime final
    {
      public:
        // Installed callbacks and the type cache borrow addresses inside this instance.
        Runtime(const Runtime&) = delete;
        Runtime& operator=(const Runtime&) = delete;
        Runtime(Runtime&&) = delete;
        Runtime& operator=(Runtime&&) = delete;
        ~Runtime() = default;

        Runtime(UA_Server* server, UA_UInt16 ns, Services& services)
          : m_server{ server }
          , m_namespace{ ns }
          , m_types{ server, ns, MODEL_ENGINEERING_UNITS, m_typeCache }
          , m_services{ services }
        {
        }
        UA_StatusCode install();
        void update(const services::Snapshot& state);
        void configureSessions();
        unsigned sessions() const
        {
            unsigned result{};
            for (const auto& session : m_sessions) {
                result += session.occupied;
            }
            return result;
        }
        template<std::meta::info Function>
        void method(NodeLocation location, const Method& annotation);
        Model& model() { return m_model; }
        void object(NodeLocation location, const Object& annotation);
        template<Units Unit, class T>
        void variable(T& value,
                      NodeLocation location,
                      const Variable& annotation,
                      std::optional<Bounds> bounds);

      private:
        static constexpr auto CAPACITY{ MODEL_SCHEMA<Model> };
        struct Binding
        {
            Runtime* owner{};
            const void* value{};
            UA_StatusCode (*encode)(Types&, const void*, UA_Variant*){};
            Quality quality{};
        };
        static UA_StatusCode read(UA_Server* /*unused*/,
                                  const UA_NodeId* /*unused*/,
                                  void* /*unused*/,
                                  const UA_NodeId* /*unused*/,
                                  void* /*context*/,
                                  UA_Boolean /*unused*/,
                                  const UA_NumericRange* /*range*/,
                                  UA_DataValue* /*out*/);
        UA_StatusCode quality(Quality policy) const;
        void installVariable(Binding binding,
                             const UA_DataType* type,
                             bool array,
                             std::size_t extent,
                             NodeLocation location,
                             const Variable& annotation);
        struct MethodBinding
        {
            Runtime* owner{};
            Access access{};
            UA_StatusCode (*invoke)(Runtime&, Session&, std::span<const UA_Variant>, UA_Variant&){};
        };
        void installMethod(MethodBinding binding,
                           NodeLocation location,
                           const Method& annotation,
                           std::span<const UA_Argument> input,
                           const UA_Argument& output);
        static UA_StatusCode dispatch(UA_Server* /*unused*/,
                                      const UA_NodeId* /*unused*/,
                                      void* /*session*/,
                                      const UA_NodeId* /*unused*/,
                                      void* /*method*/,
                                      const UA_NodeId* /*unused*/,
                                      void* /*unused*/,
                                      std::size_t /*inputs*/,
                                      const UA_Variant* /*input*/,
                                      std::size_t /*outputs*/,
                                      UA_Variant* /*output*/);
        static UA_StatusCode activate(UA_Server* /*server*/,
                                      UA_AccessControl* /*access*/,
                                      const UA_EndpointDescription* /*endpoint*/,
                                      const UA_ByteString* /*certificate*/,
                                      const UA_NodeId* /*id*/,
                                      const UA_ExtensionObject* /*identity*/,
                                      void** /*context*/);
        static void close(UA_Server* /*server*/,
                          UA_AccessControl* /*unused*/,
                          const UA_NodeId* /*unused*/,
                          void* /*context*/);
        static UA_Boolean executable(UA_Server* /*server*/,
                                     UA_AccessControl* /*unused*/,
                                     const UA_NodeId* /*unused*/,
                                     void* /*unused*/,
                                     const UA_NodeId* /*unused*/,
                                     void* /*context*/);
        UA_Server* m_server;
        UA_UInt16 m_namespace;
        std::array<RegisteredType, CAPACITY.types.size()> m_typeCache{};
        Types m_types;
        Services& m_services;
        decltype(UA_AccessControl::activateSession) m_defaultActivate{};
        std::array<Session, opcua::limits::MAX_SESSIONS> m_sessions{};
        std::array<MethodBinding, CAPACITY.methods> m_methods{};
        unsigned m_methodCount{};
        Model m_model{};
        std::array<Binding, CAPACITY.variables> m_bindings{};
        unsigned m_count{};
        UA_StatusCode m_error{};
        bool m_connected{}, m_fresh{};
        std::uint64_t m_sequence{};
        std::array<bool, 3> m_feedback{};
        bool m_robotFeedback{}, m_cartesianFeedback{}, m_configured{}, m_robotConfigured{};
        std::array<bool, 3> m_motorFeedback{};
    };
}
