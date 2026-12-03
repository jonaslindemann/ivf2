// Copyright 2015 Markus Ilmola
// This library is free software; you can redistribute it and/or
// modify it under the terms of the GNU Lesser General Public
// License as published by the Free Software Foundation; either
// version 2.1 of the License, or (at your option) any later version.
//
// Modified for ivf2 (2023-2026): glm types, std::declval in traits. See THIRD_PARTY_NOTICES.md.
//
// Modified for ivf2 (2023-2026): glm types, std::declval in traits. See THIRD_PARTY_NOTICES.md.

#ifndef GENERATOR_UTILS_HPP
#define GENERATOR_UTILS_HPP

#include <utility>

namespace generator {


/// Will have a type named "Type" that has same type as value returned by method
/// generate() of type Generator.
template <typename Generator>
class GeneratedType {
public:

	using Type =  decltype(std::declval<const Generator&>().generate());

};


/// Will have a type named "Type" that has same type as value returned by method
/// edges() for type Primitive.
template <typename Primitive>
class EdgeGeneratorType {
public:

	using Type =  decltype(std::declval<const Primitive&>().edges());

};


/// Will have a type named "Type" that has same type as value returned by method
/// triangles() for type Primitive.
template <typename Primitive>
class TriangleGeneratorType {
public:

	using Type =  decltype(std::declval<const Primitive&>().triangles());

};


/// Will have a type named "Type" that has same type as value returned by method
/// vertices() for type Primitive.
template <typename Primitive>
class VertexGeneratorType {
public:

	using Type =  decltype(std::declval<const Primitive&>().vertices());

};


/// Counts the number of steps left in the generator.
template <typename Generator>
int count(const Generator& generator) noexcept {
	Generator temp{generator};
	int c = 0;
	while (!temp.done()) {
		++c;
		temp.next();
	}
	return c;
}


}

#endif
