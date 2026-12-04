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
        constexpr auto shape = value_shape<T>();
        result.valueRank = shape.rank();
        if constexpr (shape.array) {
            static constexpr UA_UInt32 extent{ shape.dimension() };
            result.arrayDimensionsSize = 1;
            result.arrayDimensions = const_cast<UA_UInt32*>(&extent);
        }
        return result;
    }
    template<std::meta::info Function>
    void Runtime::method(std::string_view id,
                         std::string_view parent,
                         std::string_view name,
                         const Method& annotation)
    {
        if (m_error)
            return;
        using FunctionType = decltype(&[:Function:]);
        using Shape = Signature<FunctionType>;
        using Result = typename Shape::Return;
        using Arguments = typename Shape::Arguments;
        static constexpr auto parameters{ wire_parameters<Function>() };
        static_assert(parameters.size() == Shape::count);
        std::array<UA_Argument, Shape::count> input{};
        [&]<std::size_t... I>(std::index_sequence<I...>) {
            ([&] {
                static constexpr auto field = catalog::annotation<Field>(parameters[I]);
                static_assert(field.has_value(), "Method arguments require explicit descriptions");
                input[I] = argument<std::tuple_element_t<I, Arguments>>(
                  m_types, std::meta::identifier_of(parameters[I]));
                input[I].description = ua_text(field->description);
            }(), ...);
        }(std::make_index_sequence<Shape::count>{});
        constexpr auto resultMetadata = catalog::annotation<catalog::Result>(Function);
        auto output{ argument<Result>(m_types, "result") };
        static constexpr Field resultField =
          metadata_for<Result>(resultMetadata ? resultMetadata->field : Field{ "Operation result" });
        output.description = ua_text(resultField.description);
        MethodBinding binding{ this,
                               annotation.access,
                               [](Runtime& self,
                                  Session& session,
                                  std::span<const UA_Variant> input,
                                  UA_Variant& output) -> UA_StatusCode {
            if (input.size() != Shape::count)
                return input.size() < Shape::count ? UA_STATUSCODE_BADARGUMENTSMISSING
                                                   : UA_STATUSCODE_BADTOOMANYARGUMENTS;
            Arguments arguments{};
            UA_StatusCode code{};
            [&]<std::size_t... I>(std::index_sequence<I...>) {
                ([&] {
                    if (code)
                        return;
                    using Value = std::tuple_element_t<I, Arguments>;
                    constexpr auto field = field_metadata<parameters[I]>();
                    code = self.m_types.extract<Value, field.unit>(
                      input[I], std::get<I>(arguments), catalog::annotation<Bounds>(parameters[I]));
                }(), ...);
            }(std::make_index_sequence<Shape::count>{});
            if (code)
                return code;
            Call call{ self.m_services, session };
            const auto result = [&] {
                if constexpr (Shape::controlled) {
                    CommandCall command{ call, std::get<0>(arguments), std::get<1>(arguments) };
                    return [&]<std::size_t... I>(std::index_sequence<I...>) {
                        return [:Function:](command, std::get<I + 2>(arguments)...);
                    }(std::make_index_sequence<Shape::count - 2>{});
                }
                else {
                    return std::apply([&](auto&... values) { return [:Function:](call, values...); },
                                      arguments);
                }
            }();
            return self.m_types.variant<Result, resultField.unit>(result, output);
        } };
        installMethod(binding, id, parent, name, annotation, input, output);
        check(m_error);
        [&]<std::size_t... I>(std::index_sequence<I...>) {
            (m_types.argumentDescription<std::tuple_element_t<I, Arguments>>(
               id,
               std::meta::identifier_of(parameters[I]),
               *catalog::annotation<Field>(parameters[I]),
               catalog::annotation<Bounds>(parameters[I])),
             ...);
        }(std::make_index_sequence<Shape::count>{});
        m_types.argumentDescription<Result>(id, "result", resultField);
    }
}
