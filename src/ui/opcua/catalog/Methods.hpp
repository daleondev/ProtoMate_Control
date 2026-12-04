#pragma once
#include "Runtime.hpp"
#include <tuple>

namespace ui::opcua::catalog
{
    template<class T>
    UA_Argument argument(Types& types, std::string_view title)
    {
        UA_Argument result{};
        result.name = ua_string(title);
        result.dataType = types.type<T>()->typeId;
        constexpr auto shape{ value_shape<T>() };
        result.valueRank = shape.rank();
        if constexpr (shape.array) {
            static constexpr UA_UInt32 extent{ shape.dimension() };
            result.arrayDimensionsSize = 1;
            // open62541 copies the dimensions from this read-only argument description.
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast)
            result.arrayDimensions = const_cast<UA_UInt32*>(&extent);
        }
        return result;
    }
    template<std::meta::info Function>
    void Runtime::method(NodeLocation location, const Method& annotation)
    {
        if (m_error) {
            return;
        }
        using FunctionType = decltype(&[:Function:]);
        using Shape = Signature<FunctionType>;
        using Result = typename Shape::Return;
        using Arguments = typename Shape::Arguments;
        static constexpr auto parameters{ wire_parameters<Function>() };
        static_assert(parameters.size() == Shape::COUNT);
        std::array<UA_Argument, Shape::COUNT> input{};
        [&]<std::size_t... I>(std::index_sequence<I...>) {
            ([&] {
                using Field = ExportedField<parameters[I]>;
                input[I] = argument<std::tuple_element_t<I, Arguments>>(m_types, Field::NAME);
                input[I].description = ua_text(Field::METADATA.description);
            }(), ...);
        }(std::make_index_sequence<Shape::COUNT>{});
        constexpr auto result_metadata{ catalog::annotation<catalog::Result>(Function) };
        auto output{ argument<Result>(m_types, "result") };
        static constexpr Field result_field{ metadata_for<Result>(
          result_metadata ? result_metadata->field : Field{ "Operation result" }) };
        output.description = ua_text(result_field.description);
        MethodBinding binding{ this,
                               annotation.access,
                               [](Runtime& self,
                                  Session& session,
                                  std::span<const UA_Variant> input,
                                  UA_Variant& output) -> UA_StatusCode {
            if (input.size() != Shape::COUNT) {
                return input.size() < Shape::COUNT ? UA_STATUSCODE_BADARGUMENTSMISSING
                                                   : UA_STATUSCODE_BADTOOMANYARGUMENTS;
            }
            Arguments arguments{};
            UA_StatusCode code{};
            [&]<std::size_t... I>(std::index_sequence<I...>) {
                ([&] {
                    if (code) {
                        return;
                    }
                    using Value = std::tuple_element_t<I, Arguments>;
                    using Field = ExportedField<parameters[I]>;
                    code = self.m_types.extract<Value, Field::METADATA.unit>(
                      input[I], std::get<I>(arguments), Field::BOUNDS);
                }(), ...);
            }(std::make_index_sequence<Shape::COUNT>{});
            if (code) {
                return code;
            }
            Call call{ self.m_services, session };
            const auto result{ [&] {
                if constexpr (Shape::CONTROLLED) {
                    CommandCall command{
                        call, { .generation = std::get<0>(arguments), .request = std::get<1>(arguments) }
                    };
                    return [&]<std::size_t... I>(std::index_sequence<I...>) {
                        return [:Function:](command, std::get<I + 2>(arguments)...);
                    }(std::make_index_sequence<Shape::COUNT - 2>{});
                }
                else {
                    return std::apply([&](auto&... values) { return [:Function:](call, values...); },
                                      arguments);
                }
            }() };
            return self.m_types.variant<Result, result_field.unit>(result, output);
        } };
        installMethod(binding, location, annotation, input, output);
        check(m_error);
        [&]<std::size_t... I>(std::index_sequence<I...>) {
            (m_types.argumentDescription<std::tuple_element_t<I, Arguments>>(
               location.id,
               ExportedField<parameters[I]>::NAME,
               ExportedField<parameters[I]>::METADATA,
               ExportedField<parameters[I]>::BOUNDS),
             ...);
        }(std::make_index_sequence<Shape::COUNT>{});
        m_types.argumentDescription<Result>(location.id, "result", result_field);
    }
}
