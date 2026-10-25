//! MiniFS：调用者持有的一段连续镜像，目录项各自拥有预分配数据槽。
//!
//! 槽的位置和容量在制作镜像时确定，创建与删除只改名字、状态及长度，
//! 不移动槽、不分配块。普通创建只使用与 header.slot_size 同容量的空槽；
//! ROM 等大文件由制作工具预装到专用槽，不能挤占普通文件的创建名额。
//! 所有拒绝条件均在第一次修改之前检查；文件长度最后发布。

use oslab_abi as abi;

/// MiniFS v2 约定头部固定为 64 字节。
const HEADER: usize = 64;
/// 每个磁盘目录项固定 64 字节，便于按下标直接寻址。
const ENTRY: usize = 64;
/// 目录表从头部之后的字节偏移 64 起。
const TABLE: usize = 64;
/// 目录项为名称预留 48 字节，允许占满而不另存终止符。
const NAME: usize = 48;
/// 数据区和数据槽均以 4096 字节为对齐单位。
const ALIGN: usize = 4096;

/// 镜像验证或单文件操作失败的具体原因。
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Error {
    /// 头部、槽位或有效镜像边界违反磁盘格式。
    Image,
    /// 已有目录项使用同一个名称。
    Duplicate,
    /// 名称的长度、首字节或后续字符不符合规定。
    Name,
    /// 找不到容量合适的普通空槽。
    NoSpace,
    /// 没有使用指定名称的活动目录项。
    NotFound,
    /// 写入将超出文件自己的预分配槽。
    TooLarge,
}

/// 对一份已验证 MiniFS 镜像的临时可变借用。
pub struct MiniFs<'a> {
    /// 头部、目录项和文件内容都在同一片连续字节中。
    pub(crate) image: &'a mut [u8],
    /// 磁盘目录项总数，包含空闲槽。
    pub(crate) count: usize,
    /// 创建普通文件时选用的槽容量，单位为字节。
    pub(crate) ordinary_capacity: usize,
}

/// 按小端格式解码已检查范围内的两字节整数字段。
///
/// # 参数
///
/// - `bytes`：含有待解码字段的镜像字节片。
/// - `at`：相对于输入切片首字节的字段偏移。
fn le16(bytes: &[u8], at: usize) -> u16 {
    u16::from_le_bytes(bytes[at..at + 2].try_into().unwrap())
}

/// 按小端格式解码四字节字段并扩展为本机索引。
///
/// # 参数
///
/// - `bytes`：含有待解码字段的镜像字节片。
/// - `at`：相对于输入切片首字节的字段偏移。
fn le32(bytes: &[u8], at: usize) -> usize {
    u32::from_le_bytes(bytes[at..at + 4].try_into().unwrap()) as usize
}

/// 按小端格式解码八字节偏移或长度字段。
///
/// # 参数
///
/// - `bytes`：含有待解码字段的镜像字节片。
/// - `at`：相对于输入切片首字节的字段偏移。
fn le64(bytes: &[u8], at: usize) -> u64 {
    u64::from_le_bytes(bytes[at..at + 8].try_into().unwrap())
}

/// 检查单层文件名，首字节须为 ASCII 字母或数字，后续还允许点、下划线和短横线。
///
/// # 参数
///
/// - `name`：待查找或修改的单层文件名，以实际字节长度界定。
fn valid_name(name: &[u8]) -> bool {
    !name.is_empty()
        && name.len() <= NAME
        && name[0].is_ascii_alphanumeric()
        && name[1..]
            .iter()
            .all(|byte| byte.is_ascii_alphanumeric() || matches!(byte, b'.' | b'_' | b'-'))
}

/// 把目录项序号换算成相对镜像起点的字节偏移。
///
/// # 参数
///
/// - `index`：从零开始的磁盘目录项序号。
fn entry_at(index: usize) -> usize {
    TABLE + index * ENTRY
}

/// 借出活动目录项的名称，只取长度字段指定的有效字节。
///
/// # 参数
///
/// - `image`：已经验证过目录项几何的 MiniFS 镜像字节。
/// - `index`：从零开始的磁盘目录项序号。
fn used_name(image: &[u8], index: usize) -> &[u8] {
    // 偏移 1 处存名称长度，名称区自项内偏移 8 开始。
    let at = entry_at(index);
    &image[at + 8..at + 8 + image[at + 1] as usize]
}

impl<'a> MiniFs<'a> {
    /// 完整校验 MiniFS 镜像后才暴露文件。先证明目录边界，再读取各项；
    /// 每个槽必须紧接前槽，避免别名、重叠、空洞或越过有效镜像。
    /// 生产镜像和测试镜像共用格式，不把生产目录项数量写死在实现中。
    /// 校验头部、整张目录及数据区几何，全部通过才返回可操作的镜像。
    ///
    /// # 参数
    ///
    /// - `image`：整份磁盘镜像的可写借用，涵盖头部、目录、对齐区和数据槽。
    pub fn init(image: &'a mut [u8]) -> Result<Self, Error> {
        // 长度不足 64 时连固定头都无法安全读取。
        if image.len() < HEADER {
            return Err(Error::Image);
        }
        // 校验版本 2 的魔数、头与目录项尺寸、表起点和保留字节。
        if image[..8] != *b"OSLBFS2\0"
            || le16(image, 8) != 2
            || le16(image, 10) as usize != HEADER
            || le16(image, 12) as usize != ENTRY
            || le16(image, 14) as usize != NAME
            || le64(image, 24) != TABLE as u64
            || image[48..64].iter().any(|byte| *byte != 0)
        {
            return Err(Error::Image);
        }
        // 头内偏移 16 记录目录项个数。
        let count = le32(image, 16);
        // 头内偏移 20 指定普通文件槽的容量，单位为字节。
        let ordinary_capacity = le32(image, 20);
        // 空目录或不能表示整页数据槽的容量不符合镜像几何。
        if count == 0 || ordinary_capacity < ALIGN || ordinary_capacity % ALIGN != 0 {
            return Err(Error::Image);
        }
        // 固定项宽乘以项数再加表起点，得到目录后的第一个字节。
        let table_end = count
            .checked_mul(ENTRY)
            .and_then(|bytes| TABLE.checked_add(bytes))
            .ok_or(Error::Image)?;
        // 从目录末向上取整到下一页边界，得到首个数据槽的位置。
        let data = table_end.checked_add(ALIGN - 1).ok_or(Error::Image)? / ALIGN * ALIGN;
        // 推导的起点和镜像长度必须与头内的两个 64 位字段相符。
        if data > image.len()
            || le64(image, 32) != data as u64
            || le64(image, 40) != image.len() as u64
        {
            return Err(Error::Image);
        }
        // 目录和数据区之间的对齐填充属于保留区，必须全零。
        if image[table_end..data].iter().any(|byte| *byte != 0) {
            return Err(Error::Image);
        }
        // next 跟踪按磁盘顺序下一个槽应有的起点。
        let mut next = data;
        // 逐个验证全部目录项，空项仍须具有合法槽几何。
        for index in 0..count {
            // 当前目录项在镜像内的字节起点。
            let at = entry_at(index);
            // 取恰好 64 字节，后续下标都是相对这个目录项的偏移。
            let entry = &image[at..at + ENTRY];
            // 偏移 56 的小端字段给出数据槽起点。
            let start = le32(entry, 56);
            // 偏移 60 的小端字段给出该槽的固定容量。
            let capacity = le32(entry, 60);
            // 槽起点必须紧接前槽；容量至少一页且不能破坏下一槽的对齐。
            if start != next || capacity < ALIGN || capacity % ALIGN != 0 {
                return Err(Error::Image);
            }
            next = start.checked_add(capacity).ok_or(Error::Image)?;
            // 槽尾越过实际镜像便无法提供声明的容量。
            if next > image.len() {
                return Err(Error::Image);
            }
            // 空槽仍保留最后八字节几何，其他元数据应为空。
            if entry[0] == abi::MINIFS_ENTRY_STATE_FREE as u8 {
                // 空项的前 56 字节包括状态、名称、长度和保留位，均须清零。
                if entry[..56].iter().any(|byte| *byte != 0) {
                    return Err(Error::Image);
                }
                continue;
            }
            // 活动项必须带正确状态，保留位为零且文件现长不能超过自己的槽。
            if entry[0] != abi::MINIFS_ENTRY_STATE_USED as u8
                || entry[2..4].iter().any(|byte| *byte != 0)
                || le32(entry, 4) > capacity
            {
                return Err(Error::Image);
            }
            // 名称长度取自单字节字段，只用于界定名称区中的有效前缀。
            let length = entry[1] as usize;
            // 有效名不能为空或越过 48 字节；名字后的未使用空间必须为零。
            if length == 0
                || length > NAME
                || !valid_name(&entry[8..8 + length])
                || entry[8 + length..56].iter().any(|byte| *byte != 0)
            {
                return Err(Error::Name);
            }
            // 扫描本项前面的目录项，保证每个活动名称只出现一次。
            for prior in 0..index {
                // 两个活动槽名称完全相同会使查找歧义，挂载失败。
                if image[entry_at(prior)] == abi::MINIFS_ENTRY_STATE_USED as u8
                    && used_name(image, prior) == &entry[8..8 + length]
                {
                    return Err(Error::Duplicate);
                }
            }
        }
        // 最后一个数据槽必须正好到达镜像末尾，排除未描述的尾部。
        if next != image.len() {
            return Err(Error::Image);
        }
        Ok(Self {
            image,
            count,
            ordinary_capacity,
        })
    }

    /// 按名称查活动项，合法名称未命中时返回 Ok(None)。
    ///
    /// # 参数
    ///
    /// - `name`：待查找或修改的单层文件名，以实际字节长度界定。
    fn find(&self, name: &[u8]) -> Result<Option<usize>, Error> {
        // 格式错误的查询名与合法但不存在的名字需要区分。
        if !valid_name(name) {
            return Err(Error::Name);
        }
        Ok((0..self.count).find(|&index| {
            self.image[entry_at(index)] == abi::MINIFS_ENTRY_STATE_USED as u8
                && used_name(self.image, index) == name
        }))
    }

    /// 借用当前文件前缀；槽内超过 file_length 的旧字节不会被读取。
    /// 按名借出文件的当前内容，借用期间不能修改镜像。
    ///
    /// # 参数
    ///
    /// - `name`：待查找或修改的单层文件名，以实际字节长度界定。
    pub fn lookup(&self, name: &[u8]) -> Result<Option<&[u8]>, Error> {
        // 未找到合法名称时返回空结果，不构造任何文件切片。
        let Some(index) = self.find(name)? else {
            return Ok(None);
        };
        // 定位目录项，后续读它声明的数据起点和当前长度。
        let at = entry_at(index);
        // 从几何字段取数据槽在镜像内的首字节。
        let start = le32(self.image, at + 56);
        // 长度字段只覆盖有效内容，不能按槽容量暴露残留字节。
        let length = le32(self.image, at + 4);
        Ok(Some(&self.image[start..start + length]))
    }

    /// 查询现有文件的独立容量；用于系统调用在复制输入前检查 EFBIG。
    /// 返回文件当前数据槽能容纳的最大字节数。
    ///
    /// # 参数
    ///
    /// - `name`：待查找或修改的单层文件名，以实际字节长度界定。
    pub fn capacity(&self, name: &[u8]) -> Result<usize, Error> {
        // 没有该文件时不存在可查询的槽容量。
        let index = self.find(name)?.ok_or(Error::NotFound)?;
        Ok(le32(self.image, entry_at(index) + 60))
    }

    /// 名字重复优先于目录满；只选择普通容量的最低编号空项。
    /// 在普通空槽中创建空文件，成功后其他查找可以立即看到名字。
    ///
    /// # 参数
    ///
    /// - `name`：待查找或修改的单层文件名，以实际字节长度界定。
    pub fn create(&mut self, name: &[u8]) -> Result<(), Error> {
        // 先检测名字占用，避免把已存在误报为目录已满。
        if self.find(name)?.is_some() {
            return Err(Error::Duplicate);
        }
        // 选择最小的合格空槽，容量不同的专用槽保留给其既定用途。
        let index = (0..self.count)
            .find(|&index| {
                // 目录项的第一个字节标记占用，第 1 字节保存名称长度。
                let at = entry_at(index);
                self.image[at] == abi::MINIFS_ENTRY_STATE_FREE as u8
                    && le32(self.image, at + 60) == self.ordinary_capacity
            })
            .ok_or(Error::NoSpace)?;
        // 目录项的第一个字节标记占用，第 1 字节保存名称长度。
        let at = entry_at(index);
        self.image[at] = abi::MINIFS_ENTRY_STATE_USED as u8;
        self.image[at + 1] = name.len() as u8;
        self.image[at + 8..at + 8 + name.len()].copy_from_slice(name);
        Ok(())
    }

    /// 清除可变元数据，保留槽几何；旧内容在长度清零后不可达。
    /// 删除文件并把槽交还目录分配，保留其数据范围和容量。
    ///
    /// # 参数
    ///
    /// - `name`：待查找或修改的单层文件名，以实际字节长度界定。
    pub fn delete(&mut self, name: &[u8]) -> Result<(), Error> {
        // 定位活动目录项，重复删除将得到未找到错误。
        let index = self.find(name)?.ok_or(Error::NotFound)?;
        // 前 56 字节可以清空；偏移 56 到 63 的几何信息须保留。
        let at = entry_at(index);
        self.image[at..at + 56].fill(0);
        Ok(())
    }

    /// 内核已验证整个用户源区间且禁止抢占后，直接向槽复制。闭包不能
    /// 返回普通错误：第一次写之后必须完成，长度字段是最后提交点。
    /// 这省去一份最大32MiB的内核暂存副本，且不改变用户whole-file ABI。
    /// 在调用者已证明复制必成功时写入整文件内容，最后才更新长度。
    ///
    /// # 参数
    ///
    /// - `name`：待查找或修改的单层文件名，以实际字节长度界定。
    /// - `length`：参与本次检查或传送的有效字节数。
    /// - `copy`：把恰好 length 字节填入已验证目标槽的同步回调。
    pub(crate) fn write_validated(
        &mut self,
        name: &[u8],
        length: usize,
        copy: impl FnOnce(&mut [u8]),
    ) -> Result<(), Error> {
        // 先按名定位现有文件，才能确定目标数据槽。
        let index = self.find(name)?.ok_or(Error::NotFound)?;
        // 目录项基址用于读取容量、数据偏移并在末尾提交新长度。
        let at = entry_at(index);
        // 超出预分配容量时在第一次写入之前返回。
        if length > le32(self.image, at + 60) {
            return Err(Error::TooLarge);
        }
        // 取固定槽的首字节，复制范围限于所请求的新长度。
        let start = le32(self.image, at + 56);
        copy(&mut self.image[start..start + length]);
        // 目录项偏移 4 的四字节小端字段是文件现长，内容写完后才提交它。
        self.image[at + 4..at + 8].copy_from_slice(&(length as u32).to_le_bytes());
        Ok(())
    }
}
