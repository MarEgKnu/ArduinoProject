#pragma once
// Represents an array with a List-like API, in which only the first _sizeUsed array slots are utilized, up to MaxSize
template<typename T, uint8_t MaxSize>
class SizedArray {
public:
	static constexpr uint8_t Capacity = MaxSize;
	uint8_t _sizeUsed = 0; // How much size of the array is actually utilized?
	T _data[MaxSize] = {}; // The underlying array

//public:
	// Add item to the front of the array. Must check if there is available size left before calling
	void PushBack(const T& item) {
			_data[_sizeUsed] = item;
			_sizeUsed++;
	}
	// Remove item from front of array, and return it. Must check that size() is not zero before calling
	T PopBack() {
		_sizeUsed--;
		T out = _data[_sizeUsed];
		_data[_sizeUsed] = T{};
		return out;
	}
	// Pops the item at the specified index by swapping places with the back element and then popping
	// Index must not be >= Size(), and Size() must not be zero
	T PopIndex(uint8_t index) {
		T temp = _data[index];
		_data[index] = _data[Size() - 1];
		_data[Size() - 1] = temp;
		return PopBack();
	}
	// Inserts the item at the given index, shifting all items behind it by one index, increasing size by one. If there isn't any free space, the size stays the same and back element will get popped
	void InsertAt(uint8_t index, const T& item) {
		// If we have space for it, increase size by one to accomondate the new item
		if(_sizeUsed < MaxSize) {
			Resize(_sizeUsed + 1);
		}
		T previousItem = _data[index];
		_data[index] = item;
		for(int16_t i = int16_t(index + 1); i < int16_t(_sizeUsed);i++) {
			// Move the item by one index
			T tmp = _data[i];
			_data[i] = previousItem;
			previousItem = tmp;
		}
	}
	// Gets the currently used size
	uint8_t Size() const {
		return _sizeUsed;
	}
	// Gets if it is currently empty
	bool IsEmpty() const {
		return _sizeUsed == 0;
	}
	// Resizes the array to the specified new size
	void Resize(uint8_t newSize) {
		// Clear excess elements if the container is resized downwards
		if(newSize < _sizeUsed) {
			for(uint8_t i = newSize;i < _sizeUsed;i++) {
				_data[i] = T{};
			}
		}
		_sizeUsed = newSize;
	}
	void Clear() {
		Resize(0);
	}
	// Indexes the array
	T& operator[](uint8_t index) {
		return _data[index];
	}
	// Indexes the array, but const
	const T& operator[](uint8_t index) const {
		return _data[index];
	}
	
};