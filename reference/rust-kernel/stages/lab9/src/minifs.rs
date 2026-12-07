//! MiniFS 直接在借来的镜像上操作。每个文件项有 64 字节，最后 8 字节记录数据槽的起点和容量。
//! 删除文件时要留下这两个数，下一次创建还得靠它们找到空位。

use oslab_abi as abi;

const HEADER: usize = abi::MINIFS_HEADER_SIZE as usize;
const TABLE: usize = abi::MINIFS_ENTRY_TABLE_OFFSET as usize;
const ENTRY: usize = abi::MINIFS_ENTRY_SIZE as usize;
const NAME: usize = abi::MINIFS_NAME_BYTES as usize;
const ALIGN: usize = abi::MINIFS_DATA_ALIGNMENT as usize;

// 下列偏移都从当前文件项的第 0 字节算起。
const FILE_LENGTH: usize = 4;
const FILE_NAME: usize = 8;
const SLOT_OFFSET: usize = 56;
const SLOT_CAPACITY: usize = 60;

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Error {
    Image,
    Duplicate,
    Name,
    NoSpace,
    NotFound,
    TooLarge,
}

/// 一次文件操作持有的镜像及其布局。count 包含空闲的文件项。
pub struct MiniFs<'a> {
    pub(crate) image: &'a mut [u8],
    pub(crate) count: usize,
    pub(crate) ordinary_capacity: usize,
}

// 镜像可能不对齐，按字节读出小端整数。
fn le16(bytes: &[u8], at: usize) -> u16 {
    u16::from_le_bytes(bytes[at..at + 2].try_into().unwrap())
}

fn le32(bytes: &[u8], at: usize) -> usize {
    u32::from_le_bytes(bytes[at..at + FILE_LENGTH].try_into().unwrap()) as usize
}

fn le64(bytes: &[u8], at: usize) -> u64 {
    u64::from_le_bytes(bytes[at..at + FILE_NAME].try_into().unwrap())
}

/// 首字节只收字母和数字，后面还可以出现点、下划线和短横线。名字末尾没有 NUL。
pub(crate) fn valid_name(name: &[u8]) -> bool {
    !name.is_empty()
        && name.len() <= NAME
        && name[0].is_ascii_alphanumeric()
        && name[1..]
            .iter()
            .all(|byte| byte.is_ascii_alphanumeric() || matches!(byte, b'.' | b'_' | b'-'))
}

fn entry_at(index: usize) -> usize {
    TABLE + index * ENTRY
}

fn used_name(image: &[u8], index: usize) -> &[u8] {
    let at = entry_at(index);
    &image[at + FILE_NAME..at + FILE_NAME + image[at + 1] as usize]
}

impl<'a> MiniFs<'a> {
    /// 按镜像头、项表、数据槽的顺序检查。全部通过，调用者才会用这份镜像替换原来的根。
    pub fn init(image: &'a mut [u8]) -> Result<Self, Error> {
        if image.len() < HEADER {
            return Err(Error::Image);
        }
        if image[..8] != abi::MINIFS_MAGIC
            || u32::from(le16(image, 8)) != abi::MINIFS_VERSION
            || le16(image, 10) as usize != HEADER
            || le16(image, 12) as usize != ENTRY
            || le16(image, 14) as usize != NAME
            || le64(image, 24) != TABLE as u64
            || image[48..64].iter().any(|byte| *byte != 0)
        {
            return Err(Error::Image);
        }
        let count = le32(image, 16);
        let ordinary_capacity = le32(image, 20);
        if count == 0 || ordinary_capacity < ALIGN || ordinary_capacity % ALIGN != 0 {
            return Err(Error::Image);
        }

        // 先算表的末尾，再向上对齐。表后、数据区前的填充也属于这份镜像。
        let table_end = count
            .checked_mul(ENTRY)
            .and_then(|bytes| TABLE.checked_add(bytes))
            .ok_or(Error::Image)?;
        let data = table_end.checked_add(ALIGN - 1).ok_or(Error::Image)? / ALIGN * ALIGN;
        if data > image.len()
            || le64(image, 32) != data as u64
            || le64(image, 40) != image.len() as u64
        {
            return Err(Error::Image);
        }
        if image[table_end..data].iter().any(|byte| *byte != 0) {
            return Err(Error::Image);
        }

        // next 是下一槽应该开始的位置。每走一项都向前推进该项自己的容量。
        let mut next = data;
        for index in 0..count {
            let at = entry_at(index);
            let entry = &image[at..at + ENTRY];
            let start = le32(entry, SLOT_OFFSET);
            let capacity = le32(entry, SLOT_CAPACITY);
            if start != next || capacity < ALIGN || capacity % ALIGN != 0 {
                return Err(Error::Image);
            }
            next = start.checked_add(capacity).ok_or(Error::Image)?;
            if next > image.len() {
                return Err(Error::Image);
            }
            if entry[0] == abi::MINIFS_ENTRY_STATE_FREE as u8 {
                if entry[..SLOT_OFFSET].iter().any(|byte| *byte != 0) {
                    return Err(Error::Image);
                }
                continue;
            }
            if entry[0] != abi::MINIFS_ENTRY_STATE_USED as u8
                || entry[2..4].iter().any(|byte| *byte != 0)
                || le32(entry, FILE_LENGTH) > capacity
            {
                return Err(Error::Image);
            }
            let length = entry[1] as usize;
            if length == 0
                || length > NAME
                || !valid_name(&entry[FILE_NAME..FILE_NAME + length])
                || entry[FILE_NAME + length..SLOT_OFFSET]
                    .iter()
                    .any(|byte| *byte != 0)
            {
                return Err(Error::Name);
            }
            // 前面各项的名称长度都已查过，逐项比较就能发现重名。
            for prior in 0..index {
                if image[entry_at(prior)] == abi::MINIFS_ENTRY_STATE_USED as u8
                    && used_name(image, prior) == &entry[FILE_NAME..FILE_NAME + length]
                {
                    return Err(Error::Duplicate);
                }
            }
        }

        // 每个槽都在镜像内还不够。最后一个槽后面也不能多出字节。
        if next != image.len() {
            return Err(Error::Image);
        }
        Ok(Self {
            image,
            count,
            ordinary_capacity,
        })
    }

    fn find(&self, name: &[u8]) -> Result<Option<usize>, Error> {
        if !valid_name(name) {
            return Err(Error::Name);
        }
        Ok((0..self.count).find(|&index| {
            self.image[entry_at(index)] == abi::MINIFS_ENTRY_STATE_USED as u8
                && used_name(self.image, index) == name
        }))
    }

    /// 给调用者借一段文件内容。切片的长度取自文件项里的当前长度。
    pub fn lookup(&self, name: &[u8]) -> Result<Option<&[u8]>, Error> {
        let Some(index) = self.find(name)? else {
            return Ok(None);
        };
        let at = entry_at(index);
        let start = le32(self.image, at + SLOT_OFFSET);
        let length = le32(self.image, at + FILE_LENGTH);
        Ok(Some(&self.image[start..start + length]))
    }

    /// 写文件时能用多少空间，取决于这个文件自己的槽。
    pub fn capacity(&self, name: &[u8]) -> Result<usize, Error> {
        let index = self.find(name)?.ok_or(Error::NotFound)?;
        Ok(le32(self.image, entry_at(index) + SLOT_CAPACITY))
    }

    /// 挑第一个空闲的普通槽。镜像里还可能有容量不同的大文件槽，不能拿来凑数。
    pub fn create(&mut self, name: &[u8]) -> Result<(), Error> {
        if self.find(name)?.is_some() {
            return Err(Error::Duplicate);
        }
        let index = (0..self.count)
            .find(|&index| {
                let at = entry_at(index);
                self.image[at] == abi::MINIFS_ENTRY_STATE_FREE as u8
                    && le32(self.image, at + SLOT_CAPACITY) == self.ordinary_capacity
            })
            .ok_or(Error::NoSpace)?;
        let at = entry_at(index);
        self.image[at] = abi::MINIFS_ENTRY_STATE_USED as u8;
        self.image[at + 1] = name.len() as u8;
        self.image[at + FILE_NAME..at + FILE_NAME + name.len()].copy_from_slice(name);
        Ok(())
    }

    /// 把名字、状态和长度一起清零。以后即便又用了这个槽，新文件的初始长度也是 0。
    pub fn delete(&mut self, name: &[u8]) -> Result<(), Error> {
        let index = self.find(name)?.ok_or(Error::NotFound)?;
        let at = entry_at(index);
        self.image[at..at + SLOT_OFFSET].fill(0);
        Ok(())
    }

    /// 调用者先确认整段源数据都能读，再提供不会中途失败的复制操作。复制完才改长度。
    pub(crate) fn write_validated(
        &mut self,
        name: &[u8],
        length: usize,
        copy: impl FnOnce(&mut [u8]),
    ) -> Result<(), Error> {
        let index = self.find(name)?.ok_or(Error::NotFound)?;
        let at = entry_at(index);
        if length > le32(self.image, at + SLOT_CAPACITY) {
            return Err(Error::TooLarge);
        }
        let start = le32(self.image, at + SLOT_OFFSET);
        copy(&mut self.image[start..start + length]);
        self.image[at + FILE_LENGTH..at + FILE_NAME]
            .copy_from_slice(&(length as u32).to_le_bytes());
        Ok(())
    }
}
