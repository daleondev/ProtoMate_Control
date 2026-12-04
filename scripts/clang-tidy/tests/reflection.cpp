#include <array>
#include <meta>

namespace
{
    void both([[= 1]] int value);
    void both([[= 2]] int value) { static_cast<void>(value); }
    void definition(int value);
    void definition([[= 3]] int value) { static_cast<void>(value); }

    template<typename Value>
    struct Receiver
    {
        void take([[= 4]] Value);
    };

    template<std::meta::info Function>
    consteval int annotation_digits()
    {
        const auto parameter{ std::meta::parameters_of(Function).front() };
        int digits{};
        for (const auto annotation : std::meta::annotations_of(parameter)) {
            digits = 10 * digits + std::meta::extract<int>(annotation);
        }
        return digits;
    }

    consteval int sum()
    {
        int result{};
        template for (constexpr auto item : std::array{ 1, 2 }) { result += item; }
        return result;
    }

    static_assert(annotation_digits<^^both>() == 12);
    static_assert(annotation_digits<^^definition>() == 3);
    static_assert(annotation_digits<^^Receiver<int>::take>() == 4);
    static_assert(sum() == 3);
}
