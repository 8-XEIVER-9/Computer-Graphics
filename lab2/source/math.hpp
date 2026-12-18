#pragma once
//

#include <cmath>
#include <cstring>

namespace math {

constexpr float pi = 3.14159265358979323846f;

inline float radians(float degrees) { return degrees * pi / 180.0f; }

struct vec3 {
	float x = 0.0f, y = 0.0f, z = 0.0f;
};

inline vec3 operator+(vec3 a, vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline vec3 operator-(vec3 a, vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline vec3 operator-(vec3 a) { return {-a.x, -a.y, -a.z}; }
inline vec3 operator*(vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline vec3 operator*(float s, vec3 a) { return a * s; }
inline vec3 operator/(vec3 a, float s) { return {a.x / s, a.y / s, a.z / s}; }
inline vec3& operator+=(vec3& a, vec3 b) { a = a + b; return a; }
inline vec3& operator-=(vec3& a, vec3 b) { a = a - b; return a; }

inline float dot(vec3 a, vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

inline vec3 cross(vec3 a, vec3 b) {
	return {a.y * b.z - a.z * b.y,
	        a.z * b.x - a.x * b.z,
	        a.x * b.y - a.y * b.x};
}

inline float length(vec3 a) { return std::sqrt(dot(a, a)); }

inline vec3 normalize(vec3 a) {
	const float len = length(a);
	return len > 0.0f ? a / len : vec3{};
}

struct mat4 {
	float m[4][4];

	static mat4 identity() {
		mat4 r{};
		for (int i = 0; i < 4; ++i) r.m[i][i] = 1.0f;
		return r;
	}
};

inline mat4 operator*(const mat4& a, const mat4& b) {
	mat4 r{};
	for (int c = 0; c < 4; ++c)
		for (int row = 0; row < 4; ++row) {
			float s = 0.0f;
			for (int k = 0; k < 4; ++k) s += a.m[k][row] * b.m[c][k];
			r.m[c][row] = s;
		}
	return r;
}

inline vec3 transformPoint(const mat4& a, vec3 p) {
	return {a.m[0][0] * p.x + a.m[1][0] * p.y + a.m[2][0] * p.z + a.m[3][0],
	        a.m[0][1] * p.x + a.m[1][1] * p.y + a.m[2][1] * p.z + a.m[3][1],
	        a.m[0][2] * p.x + a.m[1][2] * p.y + a.m[2][2] * p.z + a.m[3][2]};
}

inline vec3 transformDirection(const mat4& a, vec3 d) {
	return {a.m[0][0] * d.x + a.m[1][0] * d.y + a.m[2][0] * d.z,
	        a.m[0][1] * d.x + a.m[1][1] * d.y + a.m[2][1] * d.z,
	        a.m[0][2] * d.x + a.m[1][2] * d.y + a.m[2][2] * d.z};
}

inline mat4 transpose(const mat4& a) {
	mat4 r{};
	for (int c = 0; c < 4; ++c)
		for (int row = 0; row < 4; ++row) r.m[c][row] = a.m[row][c];
	return r;
}


//   | 1 0 0 tx |
//   | 0 1 0 ty |
//   | 0 0 1 tz |
//   | 0 0 0 1  |
inline mat4 translate(vec3 t) {
	mat4 r = mat4::identity();
	r.m[3][0] = t.x;
	r.m[3][1] = t.y;
	r.m[3][2] = t.z;
	return r;
}

inline mat4 scale(vec3 s) {
	mat4 r = mat4::identity();
	r.m[0][0] = s.x;
	r.m[1][1] = s.y;
	r.m[2][2] = s.z;
	return r;
}

//   | 1  0    0   |
//   | 0  cos -sin |
//   | 0  sin  cos |
inline mat4 rotateX(float a) {
	mat4 r = mat4::identity();
	const float c = std::cos(a), s = std::sin(a);
	r.m[1][1] = c;  r.m[2][1] = -s;
	r.m[1][2] = s;  r.m[2][2] = c;
	return r;
}

//   |  cos 0 sin |
//   |  0   1 0   |
//   | -sin 0 cos |
inline mat4 rotateY(float a) {
	mat4 r = mat4::identity();
	const float c = std::cos(a), s = std::sin(a);
	r.m[0][0] = c;  r.m[2][0] = s;
	r.m[0][2] = -s; r.m[2][2] = c;
	return r;
}

//   | cos -sin 0 |
//   | sin  cos 0 |
//   | 0    0   1 |
inline mat4 rotateZ(float a) {
	mat4 r = mat4::identity();
	const float c = std::cos(a), s = std::sin(a);
	r.m[0][0] = c;  r.m[1][0] = -s;
	r.m[0][1] = s;  r.m[1][1] = c;
	return r;
}

inline mat4 rotateEuler(vec3 angles) {
	return rotateZ(angles.z) * rotateY(angles.y) * rotateX(angles.x);
}

inline mat4 modelMatrix(vec3 position, vec3 rotation_radians, vec3 scl) {
	return translate(position) * rotateEuler(rotation_radians) * scale(scl);
}


//   | f/aspect  0    0            0          |
//   | 0         0    f/(n-f)      n*f/(n-f)  |   (z=-n -> 0, z=-f -> 1)
//   | 0         0   -1            0          |
inline mat4 perspective(float fovy, float aspect, float n, float f) {
	const float focal = 1.0f / std::tan(fovy * 0.5f);
	mat4 r{};
	r.m[0][0] = focal / aspect;
	r.m[1][1] = -focal;
	r.m[2][2] = f / (n - f);
	r.m[3][2] = n * f / (n - f);
	r.m[2][3] = -1.0f;
	return r;
}

inline mat4 orthographic(float l, float r, float b, float t, float n, float f) {
	mat4 m = mat4::identity();
	m.m[0][0] = 2.0f / (r - l);
	m.m[1][1] = -2.0f / (t - b);
	m.m[2][2] = -1.0f / (f - n);     // z=-n -> 0, z=-f -> 1
	m.m[3][0] = -(r + l) / (r - l);
	m.m[3][1] = (t + b) / (t - b);
	m.m[3][2] = -n / (f - n);
	return m;
}

inline mat4 lookAt(vec3 eye, vec3 target, vec3 world_up) {
	const vec3 fwd = normalize(target - eye);
	const vec3 right = normalize(cross(fwd, world_up));
	const vec3 up = cross(right, fwd);

	mat4 r = mat4::identity();
	r.m[0][0] = right.x; r.m[1][0] = right.y; r.m[2][0] = right.z;
	r.m[0][1] = up.x;    r.m[1][1] = up.y;    r.m[2][1] = up.z;
	r.m[0][2] = -fwd.x;  r.m[1][2] = -fwd.y;  r.m[2][2] = -fwd.z;
	r.m[3][0] = -dot(right, eye);
	r.m[3][1] = -dot(up, eye);
	r.m[3][2] = dot(fwd, eye);
	return r;
}

} // namespace math
